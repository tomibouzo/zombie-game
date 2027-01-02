#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Core/Lighting/NightLightingSettings.h"
#include "Gameplay/Procedural/Encounter/HouseNightPlan.h"
#include "Gameplay/Procedural/HouseGenerator.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Editor.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHouseNightPlanTest, "Prototype.Encounter.NightPlan",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHouseNightPlanTest::RunTest(const FString&)
{
	const auto* Lighting = NewObject<UNightLightingSettings>();
	const FVector Moonlight = Lighting->MoonRotation().Vector();
	int32 Total = 0, Dead = 0, CutsOut = 0, FlashesOn = 0, Desk = 0, Holes = 0;
	UWorld* World = GEditor->GetEditorWorldContext().World();
	for (int32 Seed = 1; Seed <= 60; ++Seed)
	{
		FHouseGenerationSettings S, Used;
		S.Seed = Seed;
		S.RoomCount = 6;
		if (Seed % 2) // Furnished for a household, which adds desks and bedside tables.
		{
			S.Navigation.Pattern = EHouseLayoutPattern::CentralHub;
			S.Household.Profile = EHouseholdProfile::Couple;
		}
		FHouseLayout Layout;
		FString Error;
		int32 Attempts = 0;
		if (!TestTrue(TEXT("House generates"), FHouseLayoutGenerator::GenerateWithRetries(S, Used, Layout, Attempts, Error))) return false;
		const FHouseNightPlan Plan = FHouseNightPlan::Make(Used, Layout, Seed, Moonlight, *Lighting);
		const FHouseNightPlan Again = FHouseNightPlan::Make(Used, Layout, Seed, Moonlight, *Lighting);
		TestTrue(TEXT("Same seed gives the same holes"), Plan.RoofHoles == Again.RoofHoles);
		TestEqual(TEXT("Same seed gives the same lamps"), Plan.Lamps.Num(), Again.Lamps.Num());
		for (const FHouseLampPlan& Lamp : Plan.Lamps)
		{
			++Total;
			Desk += Lamp.bDesk;
			Dead += Lamp.State == EHouseLampState::Dead;
			CutsOut += Lamp.State == EHouseLampState::CutsOut;
			FlashesOn += Lamp.State == EHouseLampState::FlashesOn;
			if (!Lamp.bDesk) for (const FBox2D& Hole : Plan.RoofHoles)
				TestFalse(TEXT("Roof lamps hang from solid roof"), Hole.IsInside(FVector2D(Lamp.Position)));
		}
		Holes += Plan.RoofHoles.Num();
		for (int32 Index = 0; Index < Layout.Rooms.Num(); ++Index)
		{
			const FHouseRoom& Room = Layout.Rooms[Index];
			const FBox2D Inside = FBox2D(FVector2D(Room.Min) * Used.CellSize, FVector2D(Room.Max) * Used.CellSize).ExpandBy(-Used.WallThickness * .5);
			const int32 InRoom = Plan.RoofHoles.FilterByPredicate([&](const FBox2D& Hole) { return Inside.IsInside(Hole); }).Num();
			const bool bNeedsHole = !Plan.HasDependableLamp(Index) && !FHouseNightPlan::HasMoonWindow(Layout, Index, Moonlight);
			TestEqual(TEXT("Only a room without light gets one hole, inside its walls"), InRoom, bNeedsHole ? 1 : 0);
		}
		if (Seed > 10) continue;
		auto* House = World->SpawnActor<AHouseGenerator>();
		House->Settings = S;
		House->GenerateHouse();
		TestEqual(TEXT("Generation leaves one solid roof"), House->Roof->GetInstanceCount(), 1);
		House->SetRoofHoles(Plan.RoofHoles);
		auto RoofAbove = [&](const FVector2D& Point)
		{
			FHitResult Hit;
			return House->Roof->LineTraceComponent(Hit, FVector(Point, Used.WallHeight + 200), FVector(Point, Used.WallHeight - 5), FCollisionQueryParams());
		};
		for (const FBox2D& Hole : Plan.RoofHoles)
		{
			TestFalse(TEXT("Hole is open"), RoofAbove(Hole.GetCenter()));
			TestTrue(TEXT("Roof remains beside the hole"), RoofAbove(FVector2D(Hole.Min.X - 5, Hole.GetCenter().Y)));
			TestTrue(TEXT("Roof remains behind the hole"), RoofAbove(FVector2D(Hole.GetCenter().X, Hole.Max.Y + 5)));
		}
		World->DestroyActor(House);
	}
	TestTrue(TEXT("Most lamps are dead"), Dead > Total / 2 && Dead < Total);
	TestTrue(TEXT("Most flickering lamps rest on, and a few rest off"), CutsOut > FlashesOn && FlashesOn > 0);
	TestTrue(TEXT("Furnished houses have desk lamps"), Desk > 0);
	TestTrue(TEXT("Some rooms need a hole"), Holes > 0);
	AddInfo(FString::Printf(TEXT("%d lamps (%d desk): %d dead, %d cut out, %d flash on; %d holes in 60 houses"), Total, Desk, Dead, CutsOut, FlashesOn, Holes));
	return true;
}

#endif
