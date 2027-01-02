#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Gameplay/Procedural/HouseFurnishing.h"
#include "Gameplay/Procedural/HouseGenerationPreset.h"
#include "Gameplay/Procedural/HouseSpatial.h"
#include "Gameplay/Procedural/HouseStory.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHouseStoryTest, "Prototype.House.Story",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHouseStoryTest::RunTest(const FString&)
{
	using EType = EHouseFurnitureType;
	FString Error;
	int32 Pieces[4] = {}, Fallen[3] = {};
	FHouseGenerationSettings Sample; FHouseLayout SampleLayout;
	for (int32 Index = 0; Index < HousePresetDefaults::Initializers().Num(); ++Index)
	{
		UHouseGenerationPreset* Preset = NewObject<UHouseGenerationPreset>();
		HousePresetDefaults::Initializers()[Index](*Preset);
		for (int32 Seed = 0; Seed < 12; ++Seed)
		{
			const FString Context = FString::Printf(TEXT("Preset %d seed %d: "), Index, Seed);
			FHousePresetResult Result; FHouseGenerationSettings S; FHouseLayout Before; int32 Attempts = 0;
			if (!TestTrue(Context + TEXT("resolves"), Preset->Resolve(Seed, Result, Error))) { AddError(Error); return false; }
			Result.Request.Story.bTellStory = false;
			if (!TestTrue(Context + TEXT("generates"), FHouseLayoutGenerator::GenerateWithRetries(Result.Request, S, Before, Attempts, Error))) { AddError(Error); return false; }
			TestTrue(Context + TEXT("the story can be turned off"), Before.Event == EHouseEvent::None && Before.Ruin == EHouseRuin::None && Before.Debris.IsEmpty());
			S.Story.bTellStory = true;
			for (const EHouseEvent Event : {EHouseEvent::LeftInARush, EHouseEvent::Struggle})
				for (const EHouseRuin Ruin : {EHouseRuin::WellKept, EHouseRuin::Decayed, EHouseRuin::FallingApart})
				{
					S.Story.Event = Event;
					S.Story.Ruin = Ruin;
					FHouseLayout L = Before, Repeat = Before;
					FHouseStory::Tell(S, L);
					FHouseStory::Tell(S, Repeat);
					TestTrue(Context + TEXT("chosen event and ruin are used"), L.Event == Event && L.Ruin == Ruin);
					// Includes every walking route, doorway, overlap and the space kept for loot.
					if (!TestTrue(Context + TEXT("building still validates"), FHouseLayoutGenerator::Validate(S, L, Error))) AddError(Error);
					TestTrue(Context + TEXT("same seed tells the same story"), L.Debris.Num() == Repeat.Debris.Num() &&
						(L.Debris.IsEmpty() || L.Debris.Last().Center == Repeat.Debris.Last().Center));
					TestEqual(Context + TEXT("no furniture is lost"), L.Furniture.Num(), Before.Furniture.Num());
					for (int32 Item = 0; Item < L.Furniture.Num(); ++Item)
					{
						const FHouseFurniturePlacement& Now = L.Furniture[Item];
						const bool bMoved = Now.Center != Before.Furniture[Item].Center || Now.Yaw != 0 || Now.Pose != EHouseFurniturePose::Standing;
						const bool bBuiltIn = Now.Type == EType::KitchenCounter || Now.Type == EType::Sink || Now.Type == EType::Toilet ||
							Now.Type == EType::Bathtub || Now.Type == EType::Stove || Now.Type == EType::Fridge;
						if (bBuiltIn || S.Household.Profile == EHouseholdProfile::None) TestFalse(Context + TEXT("built-in and office furniture stays in place"), bMoved);
						if (Now.Type == EType::Desk || Now.Type == EType::BedsideTable)
							TestTrue(Context + TEXT("furniture with a lamp stays upright"), Now.Pose == EHouseFurniturePose::Standing);
						Fallen[static_cast<int32>(Event)] += Now.Pose != EHouseFurniturePose::Standing;
					}
					Pieces[static_cast<int32>(Ruin)] += L.Debris.Num();
					if (Index == 2 && Ruin == EHouseRuin::FallingApart && SampleLayout.Rooms.IsEmpty()) { Sample = S; SampleLayout = L; }
				}
		}
	}
	TestTrue(TEXT("Each level of ruin leaves more behind than the last"), Pieces[1] < Pieces[2] && Pieces[2] < Pieces[3]);
	TestTrue(TEXT("A struggle knocks over more than a rush"), Fallen[2] > Fallen[1] && Fallen[1] > 0);

	// Shares: two of five buildings had a struggle; of six, one is well kept, three are decayed, two are falling apart.
	FHouseLayout Empty;
	int32 Struggles = 0, Ruins[4] = {};
	FHouseGenerationSettings S = Sample;
	S.Story = FHouseStorySettings();
	for (int32 Seed = 0; Seed < 3000; ++Seed)
	{
		S.Seed = Seed * 7919;
		FHouseLayout L = Empty;
		FHouseStory::Tell(S, L);
		Struggles += L.Event == EHouseEvent::Struggle;
		++Ruins[static_cast<int32>(L.Ruin)];
	}
	TestTrue(TEXT("Struggle share"), FMath::Abs(Struggles / 3000.0 - .4) < .04);
	TestTrue(TEXT("Well kept share"), FMath::Abs(Ruins[1] / 3000.0 - 1 / 6.0) < .04);
	TestTrue(TEXT("Decayed share"), FMath::Abs(Ruins[2] / 3000.0 - 3 / 6.0) < .04);
	TestTrue(TEXT("Falling apart share"), FMath::Abs(Ruins[3] / 3000.0 - 2 / 6.0) < .04);

	S.Story.WellKeptShare = S.Story.DecayedShare = S.Story.FallingApartShare = 0;
	TestFalse(TEXT("Ruin shares cannot all be zero"), FHouseStory::ValidateSettings(S, Error));
	S.Story = FHouseStorySettings();
	S.Story.StruggleShare = 2;
	TestFalse(TEXT("Struggle share above one rejected"), FHouseStory::ValidateSettings(S, Error));

	if (!TestFalse(TEXT("Sample with debris"), SampleLayout.Debris.IsEmpty())) return false;
	FHouseLayout Broken = SampleLayout;
	Broken.Debris[0].RoomIndex = Broken.Rooms.Num();
	TestFalse(TEXT("Debris in a missing room rejected"), FHouseStory::Validate(Sample, Broken, Error));
	Broken = SampleLayout;
	Broken.Debris[0].Center = FVector(-500, -500, 1);
	TestFalse(TEXT("Debris outside its room rejected"), FHouseStory::Validate(Sample, Broken, Error));
	// A raised piece is fine in a doorway, but not in the open where loot may lie.
	Broken = SampleLayout;
	const int32 Living = Broken.Rooms.IndexOfByPredicate([](const FHouseRoom& Room) { return Room.RoomType == EHouseRoomType::LivingRoom; });
	const FBox2D Room = FHouseSpatial::RoomBounds(Sample, Broken.Rooms[Living]);
	FHouseDebris& Piece = Broken.Debris[0];
	Piece.Type = EHouseDebrisType::Rubble;
	Piece.RoomIndex = Living;
	Piece.Size = FVector(Room.GetSize().X - 10, Room.GetSize().Y - 10, 12);
	Piece.Center = FVector(Room.GetCenter().X, Room.GetCenter().Y, 6);
	Piece.Yaw = 0;
	TestFalse(TEXT("Debris that could hide loot rejected"), FHouseStory::Validate(Sample, Broken, Error));
	return true;
}
#endif
