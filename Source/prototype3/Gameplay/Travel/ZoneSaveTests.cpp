#include "Gameplay/Travel/ZoneSave.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Kismet/GameplayStatics.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Shelter/Build/ShelterPiece.h"

// No world or user slots. Catch omitted reflected fields that would orphan stored items or duplicate loot.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZoneSaveIdentityTest, "Prototype.Travel.SaveIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FZoneSaveIdentityTest::RunTest(const FString& Parameters)
{
	auto* Before = NewObject<UZoneSave>();
	Before->Version = 1;
	TestEqual(TEXT("A save without water data has no effect to restore"), Before->StaminaEaseSeconds, 0.f);
	Before->Health = 37.f;
	Before->StaminaEaseSeconds = 42.f;
	Before->Held = FGuid::NewGuid();
	auto& HeldEntry = Before->Entries.AddDefaulted_GetRef();
	HeldEntry.PocketId = TEXT("Hands");
	HeldEntry.Item.InstanceId = Before->Held;
	auto& Chest = Before->Pieces.AddDefaulted_GetRef();
	Chest.ChestPocket = TEXT("Chest_fixture");
	Chest.Placement.Slot.Coord = FIntPoint(2, 4);
	Chest.Placement.Turns = 3;
	auto& Stored = Before->Entries.AddDefaulted_GetRef();
	Stored.Item.InstanceId = FGuid::NewGuid();
	Stored.PocketId = Chest.ChestPocket;
	Stored.AngleDegrees = 45;
	Stored.Item.LoadedRounds = 3;
	auto& Drop = Before->Drops.AddDefaulted_GetRef();
	Drop.Item.InstanceId = FGuid::NewGuid();
	Drop.Transform = FTransform(FVector(60, 12, 9));
	Drop.Item.LoadedRounds = 0;

	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Serialize slot"), UGameplayStatics::SaveGameToMemory(Before, Bytes))) return false;
	auto* After = Cast<UZoneSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Read slot"), After)
		|| !TestEqual(TEXT("Inventory count"), After->Entries.Num(), 2)
		|| !TestEqual(TEXT("Piece count"), After->Pieces.Num(), 1)
		|| !TestEqual(TEXT("Loose drop count"), After->Drops.Num(), 1)) return false;
	TestEqual(TEXT("Version"), After->Version, 1);
	TestEqual(TEXT("Health"), After->Health, 37.f);
	TestEqual(TEXT("Water effect"), After->StaminaEaseSeconds, 42.f);
	TestTrue(TEXT("Held identity"), After->Held == Before->Held && After->Held == After->Entries[0].Item.InstanceId);
	TestTrue(TEXT("Chest ownership"), After->Pieces[0].ChestPocket == Chest.ChestPocket &&
		After->Entries[1].PocketId == Chest.ChestPocket && After->Entries[1].Item.InstanceId == Stored.Item.InstanceId);
	TestEqual(TEXT("Inventory rotation"), After->Entries[1].AngleDegrees, 45.);
	TestTrue(TEXT("Piece slot"), After->Pieces[0].Placement.Slot == Chest.Placement.Slot);
	TestEqual(TEXT("Piece rotation"), After->Pieces[0].Placement.Turns, 3);
	TestTrue(TEXT("Drop identity and position"), After->Drops[0].Item.InstanceId == Drop.Item.InstanceId
		&& After->Drops[0].Transform.Equals(Drop.Transform));
	TestEqual(TEXT("Stored rounds"), After->Entries[1].Item.LoadedRounds, 3);
	TestEqual(TEXT("An emptied pistol stays empty"), After->Drops[0].Item.GetLoadedRounds(10), 0);
	TestEqual(TEXT("Unrecorded rounds read as a full magazine"), After->Entries[0].Item.GetLoadedRounds(10), 10);
	return true;
}
#endif
