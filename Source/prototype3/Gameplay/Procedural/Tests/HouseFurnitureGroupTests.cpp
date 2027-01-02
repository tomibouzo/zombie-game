#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Gameplay/Procedural/HouseFurnishing.h"
#include "Gameplay/Procedural/HouseGenerationPreset.h"
#include "Gameplay/Procedural/HouseSpatial.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHouseFurnitureGroupTest, "Prototype.House.FurnitureGroups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHouseFurnitureGroupTest::RunTest(const FString&)
{
	using EType = EHouseFurnitureType;
	TMap<EType, int32> Seen;
	FHouseGenerationSettings Sample; FHouseLayout SampleLayout;
	for (int32 Index = 0; Index < HousePresetDefaults::Initializers().Num(); ++Index)
	{
		UHouseGenerationPreset* Preset = NewObject<UHouseGenerationPreset>();
		HousePresetDefaults::Initializers()[Index](*Preset);
		Preset->FixedSettings.Story.bTellStory = false; // Groups as they were placed, before anything was knocked over.
		for (int32 Seed = 0; Seed < 20; ++Seed)
		{
			const FString Context = FString::Printf(TEXT("Preset %d seed %d: "), Index, Seed);
			FHousePresetResult Result; FHouseGenerationSettings S; FHouseLayout L; FString Error; int32 Attempts = 0;
			if (!TestTrue(Context + TEXT("generates"), Preset->Resolve(Seed, Result, Error) &&
				FHouseLayoutGenerator::GenerateWithRetries(Result.Request, S, L, Attempts, Error))) { AddError(Error); return false; }
			TestTrue(Context + TEXT("bodies, access areas and walking routes validate"), FHouseLayoutGenerator::Validate(S, L, Error));
			for (int32 RoomIndex = 0; RoomIndex < L.Rooms.Num(); ++RoomIndex)
				if (L.Rooms[RoomIndex].RoomType == EHouseRoomType::Bathroom)
					TestTrue(Context + TEXT("bathroom has a toilet"), L.Furniture.ContainsByPredicate([&](const FHouseFurniturePlacement& F)
						{ return F.RoomIndex == RoomIndex && F.Type == EType::Toilet; }));
			for (const FHouseFurniturePlacement& Item : L.Furniture)
			{
				const bool bAlwaysGrouped = Item.Type == EType::Chair || Item.Type == EType::BedsideTable || Item.Type == EType::CoffeeTable ||
					Item.Type == EType::DiningChair || Item.Type == EType::TVStand;
				if (bAlwaysGrouped) TestTrue(Context + TEXT("piece stands with its main piece"), Item.GroupAnchor != INDEX_NONE);
				if (!L.Furniture.IsValidIndex(Item.GroupAnchor)) continue;
				const FHouseFurniturePlacement& Main = L.Furniture[Item.GroupAnchor];
				const FBox2D Body = FHouseSpatial::FurnitureBody(S, Item), MainBody = FHouseSpatial::FurnitureBody(S, Main);
				TestEqual(Context + TEXT("group shares a room"), Item.RoomIndex, Main.RoomIndex);
				TestFalse(Context + TEXT("grouped bodies stay apart"), FHouseSpatial::Overlaps(Body, MainBody));
				// A TV stands across the room from its sofa; an armchair sits past the coffee table.
				if (Item.Type != EType::TVStand)
					TestTrue(Context + TEXT("group stays close together"), FHouseSpatial::Overlaps(Body.ExpandBy(Item.Type == EType::Armchair ? 80 : 50), MainBody));
				if (Item.Type == EType::Chair)
				{
					TestEqual(Context + TEXT("chair faces its desk"), Item.QuarterTurns, (Main.QuarterTurns + 2) % 4);
					TestTrue(Context + TEXT("chair is in front of its desk"), FHouseSpatial::Overlaps(Body, FHouseSpatial::FurnitureAccess(S, Main)));
				}
				else if (Item.Type == EType::TVStand)
				{
					TestEqual(Context + TEXT("TV faces its sofa"), Item.QuarterTurns, (Main.QuarterTurns + 2) % 4);
					TestTrue(Context + TEXT("TV is in front of its sofa"), FVector2D::DotProduct(Item.Center - Main.Center, FHouseSpatial::FurnitureFacing(Main.QuarterTurns)) > 0);
				}
				else if (Item.Type == EType::DiningChair)
					TestTrue(Context + TEXT("dining chair faces its table"), FHouseSpatial::Overlaps(MainBody,
						FBox2D(Item.Center, Item.Center).ExpandBy(5).ShiftBy(FHouseSpatial::FurnitureFacing(Item.QuarterTurns) * 50)));
				else if (Item.Type == EType::Armchair)
					TestEqual(Context + TEXT("armchair stands sideways to its sofa"), (Item.QuarterTurns + Main.QuarterTurns) % 2, 1);
				else TestEqual(Context + TEXT("group faces the same way"), Item.QuarterTurns, Main.QuarterTurns);
				++Seen.FindOrAdd(Item.Type);
				if (Item.Type == EType::BedsideTable && SampleLayout.Furniture.IsEmpty()) { Sample = S; SampleLayout = L; }
			}
		}
	}
	for (const EType Type : {EType::Chair, EType::BedsideTable, EType::CoffeeTable, EType::Fridge, EType::Sink, EType::DiningChair,
		EType::TVStand, EType::Armchair, EType::Stove})
		TestTrue(TEXT("Every kind of group appears"), Seen.Contains(Type));

	// A bad link must not hide furniture that is out of place.
	if (!TestFalse(TEXT("Sample with a bedside table"), SampleLayout.Furniture.IsEmpty())) return false;
	FString Error;
	const int32 Table = SampleLayout.Furniture.IndexOfByPredicate([](const FHouseFurniturePlacement& F) { return F.Type == EType::BedsideTable; });
	for (const int32 BadAnchor : {Table, SampleLayout.Furniture.Num(), -2})
	{
		FHouseLayout Broken = SampleLayout;
		Broken.Furniture[Table].GroupAnchor = BadAnchor;
		TestFalse(TEXT("Invalid group link rejected"), FHouseFurnishing::Validate(Sample, Broken, Error));
	}
	FHouseLayout Broken = SampleLayout;
	const int32 Main = Broken.Furniture[Table].GroupAnchor;
	Broken.Furniture[Table].Center = Broken.Furniture[Main].Center;
	TestFalse(TEXT("Grouped pieces cannot overlap"), FHouseFurnishing::Validate(Sample, Broken, Error));
	Broken = SampleLayout;
	Broken.Furniture[Table].AccessTurns = 4;
	TestFalse(TEXT("Invalid access side rejected"), FHouseFurnishing::Validate(Sample, Broken, Error));
	return true;
}
#endif
