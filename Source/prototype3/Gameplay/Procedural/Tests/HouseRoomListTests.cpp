#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Gameplay/Procedural/HouseGenerationPreset.h"
#include "Gameplay/Procedural/HouseRoomLists.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHouseRoomListTest, "Prototype.House.RoomLists",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHouseRoomListTest::RunTest(const FString&)
{
	using EType = EHouseFurnitureType;
	const TArray<EType> ListTypes{EType::TVStand, EType::Armchair, EType::Bookshelf, EType::Stove, EType::DiningTable,
		EType::DiningChair, EType::Bathtub, EType::Dresser, EType::HallTable};

	// Adding the lists twice changes nothing, and a full catalogue is left alone.
	TArray<FHouseFurnitureRule> Rules;
	FHouseRoomLists::AddMissing(Rules);
	const int32 ListSize = Rules.Num();
	for (const EType Type : ListTypes)
		TestTrue(TEXT("Every new piece is in a room list"), Rules.ContainsByPredicate([&](const FHouseFurnitureRule& R) { return R.Type == Type; }));
	FHouseRoomLists::AddMissing(Rules);
	TestEqual(TEXT("Lists are added once"), Rules.Num(), ListSize);
	TArray<FHouseFurnitureRule> Full;
	Full.SetNum(64);
	FHouseRoomLists::AddMissing(Full);
	TestEqual(TEXT("Catalogue limit respected"), Full.Num(), 64);

	// A house saved before the lists existed gets them, unless they are turned off.
	TMap<EType, int32> Seen;
	for (int32 Seed = 0; Seed < 20; ++Seed)
	{
		UHouseGenerationPreset* Preset = NewObject<UHouseGenerationPreset>();
		HousePresetDefaults::Initializers()[2](*Preset);
		FHousePresetResult Result; FHouseGenerationSettings S; FHouseLayout L; FString Error; int32 Attempts = 0;
		if (!TestTrue(TEXT("Preset resolves"), Preset->Resolve(Seed, Result, Error))) { AddError(Error); return false; }
		FHouseGenerationSettings Saved = Result.Request;
		Saved.FurnitureRules.RemoveAll([&](const FHouseFurnitureRule& R) { return ListTypes.Contains(R.Type); });
		for (const bool bLists : {true, false})
		{
			Saved.bUseRoomLists = bLists;
			if (!TestTrue(TEXT("Saved catalogue generates"), FHouseLayoutGenerator::GenerateWithRetries(Saved, S, L, Attempts, Error))) { AddError(Error); return false; }
			TestTrue(TEXT("Saved catalogue validates"), FHouseLayoutGenerator::Validate(S, L, Error));
			for (const FHouseFurniturePlacement& Item : L.Furniture)
			{
				if (!ListTypes.Contains(Item.Type)) continue;
				TestTrue(TEXT("Lists can be turned off"), bLists);
				++Seen.FindOrAdd(Item.Type);
			}
			for (int32 Room = 0; bLists && Room < L.Rooms.Num(); ++Room)
			{
				auto Has = [&](EType Type) { return L.Furniture.ContainsByPredicate([&](const FHouseFurniturePlacement& F) { return F.RoomIndex == Room && F.Type == Type; }); };
				if (Has(EType::Bathtub)) TestTrue(TEXT("A bath leaves room for the sink and toilet"), Has(EType::Sink) && Has(EType::Toilet));
			}
		}
	}
	for (const EType Type : ListTypes) TestTrue(TEXT("Every new piece appears in family houses"), Seen.Contains(Type));
	return true;
}
#endif
