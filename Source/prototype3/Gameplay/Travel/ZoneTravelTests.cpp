#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Gameplay/Travel/ZoneSave.h"
#include "Gameplay/Travel/ZoneTravelComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/GameModes/prototype3GameMode.h"
#include "Core/PlayerControllers/prototype3PlayerController.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Gameplay/Player/Vitals/PlayerVitalsComponent.h"
#include "Gameplay/Procedural/Encounter/HouseEncounter.h"
#include "Gameplay/Procedural/HouseGenerationPreset.h"
#include "Gameplay/Shelter/Build/ShelterBuildArea.h"
#include "Gameplay/Shelter/Interaction/ShelterInteractivePieces.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "NavigationSystem.h"
#include "UI/Inventory/InventoryDemoData.h"

struct FZoneTravelTestAccess
{
	static UZoneTravelComponent* Attach(Aprototype3PlayerController* PC, AShelterBuildArea* Area, UInventoryComponent* Inventory,
		UPlayerItemUseComponent* Use, UPlayerVitalsComponent* Vitals, const FString& Prefix)
	{
		auto* Travel = NewObject<UZoneTravelComponent>(PC);
		Travel->PC = PC;
		Travel->Area = Area;
		Travel->Inventory = Inventory;
		Travel->Use = Use;
		Travel->Vitals = Vitals;
		Travel->SlotPrefix = Prefix;
		Travel->RegisterComponent();
		return Travel;
	}
	static void UseSlot(UZoneTravelComponent* Travel, int32 Slot) { Travel->Slot = Slot; }
	static bool Save(UZoneTravelComponent* Travel) { return Travel->Save(); }
	static UZoneSave* Capture(UZoneTravelComponent* Travel) { return Travel->Capture(); }
	static bool Restore(UZoneTravelComponent* Travel, const UZoneSave& Data) { return Travel->Restore(Data); }
	static bool Load(UZoneTravelComponent* Travel, int32 Slot)
	{
		auto* Data = Cast<UZoneSave>(UGameplayStatics::LoadGameFromSlot(Travel->ReadableSlot(Slot), 0));
		return Data && Travel->Restore(*Data);
	}
};

namespace
{
/** One separate game session: its own world, shelter and player, without starting Play. */
struct FSession
{
	UWorld* World = nullptr;
	AShelterBuildArea* Area = nullptr;
	ACharacter* Player = nullptr;
	UInventoryComponent* Inventory = nullptr;
	UPlayerItemUseComponent* Use = nullptr;
	UPlayerVitalsComponent* Vitals = nullptr;
	Aprototype3PlayerController* PC = nullptr;
	UZoneTravelComponent* Travel = nullptr;

	explicit FSession(const FString& Prefix, bool bShelterMap = false)
	{
		// The map's own (default) navigation exists before the game mode starts, as it does when the level loads.
		const auto Init = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
			.CreateNavigation(bShelterMap).CreateAISystem(false).ShouldSimulatePhysics(true);
		UPackage* Package = bShelterMap ? CreatePackage(*(TEXT("/Temp/") + Prefix + TEXT("/Lvl_Shelter"))) : nullptr;
		World = UWorld::CreateWorld(EWorldType::Game, false, bShelterMap ? FName(TEXT("Lvl_Shelter")) : NAME_None,
			Package, true, ERHIFeatureLevel::Num, &Init);
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		Area = World->SpawnActor<AShelterBuildArea>();
		Area->DispatchBeginPlay();
		Player = World->SpawnActor<ACharacter>(FVector(600, -365, 100), FRotator::ZeroRotator);
		Player->GetCapsuleComponent()->SetCapsuleSize(34, 96);
		Inventory = NewObject<UInventoryComponent>(Player);
		Inventory->RegisterComponent();
		Vitals = NewObject<UPlayerVitalsComponent>(Player);
		Vitals->RegisterComponent();
		Vitals->InitializeVitals(100, 100, 50, .25f);
		Use = NewObject<UPlayerItemUseComponent>(Player);
		Use->bSpawnTestSpikes = false;
		Use->RegisterComponent();
		Player->DispatchBeginPlay();
		if (bShelterMap) return;
		auto* Type = LoadClass<Aprototype3PlayerController>(nullptr,
			TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonPlayerController.BP_FirstPersonPlayerController_C"));
		PC = World->SpawnActor<Aprototype3PlayerController>(Type);
		PC->Possess(Player);
		Travel = FZoneTravelTestAccess::Attach(PC, Area, Inventory, Use, Vitals, Prefix);
		PC->DispatchBeginPlay();
	}
	~FSession()
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	}
};

FShelterSlot At(EShelterSlotKind Kind, int32 X, int32 Y)
{
	FShelterSlot Slot;
	Slot.Kind = Kind;
	Slot.Coord = FIntPoint(X, Y);
	Slot.bAlongX = Kind == EShelterSlotKind::Edge;
	return Slot;
}

UShelterPieceDefinition* Piece(const TCHAR* Name)
{
	return LoadObject<UShelterPieceDefinition>(nullptr,
		*FString::Printf(TEXT("/Game/Shelter/Pieces/DA_ShelterPiece_%s.DA_ShelterPiece_%s"), Name, Name));
}

FString SlotFile(const FString& Prefix)
{
	return FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Prefix + TEXT("_1.sav"));
}
}

/** Real trips need the encounter's navigation in Lvl_Shelter, whose saved settings use Unreal's default. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZoneShelterTripsTest, "Prototype.Travel.ShelterTrips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FZoneShelterTripsTest::RunTest(const FString&)
{
	FSession Session(TEXT("ZoneTripsCheck"), true);
	auto* ModeType = LoadClass<Aprototype3GameMode>(nullptr,
		TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonGameMode.BP_FirstPersonGameMode_C"));
	if (!TestNotNull(TEXT("Shelter game mode"), ModeType)) return false;
	auto* Mode = Session.World->SpawnActor<Aprototype3GameMode>(ModeType);
	FString Error;
	Mode->InitGame(TEXT("Lvl_Shelter"), FString(), Error);
	// The engine initializes whichever navigation exists once the game mode has started.
	FNavigationSystem::AddNavigationSystemToWorld(*Session.World, FNavigationSystemRunMode::GameMode);

	AHouseEncounter* Previous = nullptr;
	for (int32 Trip = 0; Trip < 6; ++Trip)
	{
		const double Site = Trip % 2 == 0 ? 12000 : -12000;
		auto* Zone = Session.World->SpawnActor<AHouseEncounter>(FVector(Site, 0, 0), FRotator::ZeroRotator);
		Zone->bStartOnBeginPlay = false;
		Zone->Preset = HousePresetDefaults::LoadOrDefault(Trip % 3);
		Zone->HouseSettings.Seed = 4100 + Trip;
		Zone->DispatchBeginPlay();
		Zone->Prepare(Session.Player);
		for (int32 Step = 0; Step < 40 && Zone->State == EHouseEncounterState::Preparing; ++Step)
		{
			auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Session.World);
			Nav->ProcessPendingOctreeUpdates();
			Nav->Build();
			for (TActorIterator<ANavigationData> It(Session.World); It; ++It) It->EnsureBuildCompletion();
			Zone->Activate();
		}
		if (!TestTrue(FString::Printf(TEXT("Trip %d starts"), Trip + 1), Zone->State == EHouseEncounterState::Active))
		{
			AddError(Zone->LastError);
			return false;
		}
		TestTrue(TEXT("Player arrives at the new site"), FMath::Abs(Session.Player->GetActorLocation().X - Site) < 6000);
		if (Previous) Previous->Destroy();
		Previous = Zone;

		for (int32 Exit = 0; Exit < 2; ++Exit)
		{
			Zone->CheckExit();
			Session.Player->SetActorLocation(Zone->Placement.ExitFeet + FVector(0, 0, 96));
			TestTrue(TEXT("Leaving offers destinations"), Zone->CheckExit());
			TestTrue(TEXT("Stay here returns to the entrance"), Zone->ReturnToSpawn());
		}
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZoneRestoreTest, "Prototype.Travel.SaveAndRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FZoneRestoreTest::RunTest(const FString&)
{
	using K = EShelterSlotKind;
	using R = EShelterBuildResult;
	const FString Prefix = TEXT("AutomationCheck_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	ON_SCOPE_EXIT
	{
		for (const TCHAR* Suffix : { TEXT("_1.sav"), TEXT("_1_previous.sav"), TEXT("_1.sav.pending") })
			IFileManager::Get().Delete(*(FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Prefix + Suffix)), false, false, true);
	};

	const FShelterSlot FirstWall = At(K::Edge, 1, 1), SecondWall = At(K::Edge, 1, 3);
	const FShelterSlot FirstRoof = At(K::Roof, 1, 1), SecondRoof = At(K::Roof, 1, 2);
	const FShelterSlot DoorSlot = At(K::Edge, 4, 4), LampSlot = At(K::Cell, 3, 1), ChestSlot = At(K::Cell, 0, 1), StockSlot = At(K::Cell, 4, 1);
	FGuid Held, InChest, Stocked, Dropped, Pistol, SpareMagazine, ChestSack, FloorSack;
	FInventoryEntry PistolBefore;
	FName ChestPocket;
	int32 Carried = 0;
	{
		FSession Before(Prefix);
		TestEqual(TEXT("First wall"), Before.Area->PlacePiece(FirstWall, Piece(TEXT("Wall")), 0), R::Success);
		TestEqual(TEXT("First roof"), Before.Area->PlacePiece(FirstRoof, Piece(TEXT("Roof")), 0), R::Success);
		TestEqual(TEXT("Second roof"), Before.Area->PlacePiece(SecondRoof, Piece(TEXT("Roof")), 0), R::Success);
		TestEqual(TEXT("Later wall"), Before.Area->PlacePiece(SecondWall, Piece(TEXT("Wall")), 0), R::Success);
		TestEqual(TEXT("Remove the original wall"), Before.Area->RemoveAt(FirstWall), R::Success);
		TestEqual(TEXT("Door"), Before.Area->PlacePiece(DoorSlot, Piece(TEXT("Door")), 1), R::Success);
		TestEqual(TEXT("Lamp"), Before.Area->PlacePiece(LampSlot, Piece(TEXT("Lamp")), 0), R::Success);
		TestEqual(TEXT("Chest"), Before.Area->PlacePiece(ChestSlot, Piece(TEXT("Chest")), 0), R::Success);
		TestEqual(TEXT("Stock"), Before.Area->PlacePiece(StockSlot, Piece(TEXT("Bandage")), 0), R::Success);
		if (HasAnyErrors()) return false;
		auto* Door = Cast<AShelterDoorPiece>(Before.Area->GetPieceAt(DoorSlot));
		Door->Interact(Before.Player);
		auto* Lamp = Cast<AShelterLampPiece>(Before.Area->GetPieceAt(LampSlot));
		if (Lamp->IsLit()) Lamp->Interact(Before.Player);
		Stocked = Cast<AShelterStockPiece>(Before.Area->GetPieceAt(StockSlot))->GetStockItem()->GetItem().InstanceId;

		// Loot is carried under the encounter's profile, which the player may not have owned before the trip.
		auto* Catalog = NewObject<UInventoryComponent>(Before.Player);
		InventoryDemo::Populate(Catalog);
		FInventoryItemProfile Looted, Beans, Existing;
		Catalog->GetProfile(TEXT("SmallBackpack_TestOnly"), Looted);
		Catalog->GetProfile(TEXT("CannedBeans_TestOnly"), Beans);
		if (!Before.Inventory->GetProfile(Looted.Id, Existing)) Before.Inventory->RegisterProfile(Looted);
		const FItemInstance Bag = FItemInstance::Create(Looted.Definition);
		Held = Bag.InstanceId;
		TestEqual(TEXT("Loot goes to hands"), Before.Inventory->AddItem(Bag, Looted.Id, TEXT("Hands"), FVector2D(5000, 5000), 0), EInventoryResult::Success);
		TestTrue(TEXT("Loot is held"), Before.Use->EquipToHands(Held));

		auto* Chest = Cast<AShelterChestPiece>(Before.Area->GetPieceAt(ChestSlot));
		ChestPocket = Chest->GetOrCreateStoragePocket(*Before.Inventory);
		const FItemInstance Stored = FItemInstance::Create(Beans.Definition);
		InChest = Stored.InstanceId;
		TestEqual(TEXT("Item goes in chest"), Before.Inventory->AddItem(Stored, Beans.Id, ChestPocket, FVector2D(200, 200), 30), EInventoryResult::Success);
		auto* Loose = ADroppedItem::SpawnWorldItem(Before.World, Beans, FTransform(FVector(900, -300, 50)));
		Dropped = Loose->GetItem().InstanceId;
		for (const FInventoryEntry& Item : Before.Inventory->GetEntries())
			if (Item.Item.Definition && Item.Item.Definition->ItemId == TEXT("Pistol")) Pistol = Item.Item.InstanceId;
		TestTrue(TEXT("Carried pistol is partly loaded"), Before.Inventory->SetLoadedRounds(Pistol, 4));
		// Ammunition in a pocket, in the chest and on the floor of the base.
		for (const FInventoryEntry& Item : Before.Inventory->GetEntries())
			if (Item.Item.Definition->ItemId == TEXT("PistolMagazine")) SpareMagazine = Item.Item.InstanceId;
		TestTrue(TEXT("Spare magazine is partly loaded"), Before.Inventory->SetLoadedRounds(SpareMagazine, 6));
		Before.Inventory->GetItem(Pistol, PistolBefore);
		for (const FInventoryItemProfile& Profile : InventoryDemo::AmmoProfiles())
		{
			const FItemInstance Sack = FItemInstance::Create(Profile.Definition, FMath::Min(7, Profile.Definition->MaxStackSize));
			if (Profile.Definition->ItemId == TEXT("Ammo46mm"))
			{
				ChestSack = Sack.InstanceId;
				TestEqual(TEXT("Sack goes in chest"), Before.Inventory->AddItem(Sack, Profile.Id, ChestPocket, FVector2D(60, 60), 0), EInventoryResult::Success);
			}
			if (Profile.Definition->ItemId == TEXT("Ammo12Gauge"))
			{
				auto* Shells = ADroppedItem::SpawnWorldItem(Before.World, Profile, FTransform(FVector(900, -200, 50)), 7);
				if (TestNotNull(TEXT("Loose shells"), Shells)) FloorSack = Shells->GetItem().InstanceId;
			}
		}
		Before.Vitals->ApplyDamage(40, false);
		Before.Vitals->RefreshStamina(50);
		Carried = Before.Inventory->GetEntries().Num();
		FZoneTravelTestAccess::UseSlot(Before.Travel, 0);
		if (!TestTrue(TEXT("Write the slot to disk"), FZoneTravelTestAccess::Save(Before.Travel))) return false;
		FZoneTravelTestAccess::UseSlot(Before.Travel, INDEX_NONE);
	}
	{
		FSession After(Prefix);
		if (!TestTrue(TEXT("Load the slot in a new session"), FZoneTravelTestAccess::Load(After.Travel, 0))) return false;
		FString Error;
		TestTrue(TEXT("Restored base is valid"), After.Area->GetModel().Validate(Error));
		TestEqual(TEXT("Every piece returns once"), After.Area->GetModel().Placements.Num(), 7);
		for (const auto& Slot : { SecondWall, FirstRoof, SecondRoof, DoorSlot, LampSlot, ChestSlot, StockSlot })
			TestNotNull(TEXT("Piece returns to its slot"), After.Area->GetPieceAt(Slot));
		TestNull(TEXT("Removed wall stays removed"), After.Area->GetPieceAt(FirstWall));
		auto* Door = Cast<AShelterDoorPiece>(After.Area->GetPieceAt(DoorSlot));
		auto* Lamp = Cast<AShelterLampPiece>(After.Area->GetPieceAt(LampSlot));
		auto* Chest = Cast<AShelterChestPiece>(After.Area->GetPieceAt(ChestSlot));
		TestTrue(TEXT("Door stays open"), Door && Door->IsOpen());
		TestTrue(TEXT("Lamp stays off"), Lamp && !Lamp->IsLit());
		TestEqual(TEXT("Door rotation"), After.Area->GetModel().Find(DoorSlot)->Turns, 1);
		FInventoryEntry Entry;
		TestTrue(TEXT("Chest keeps its item and angle"), After.Inventory->GetItem(InChest, Entry) && Entry.PocketId == ChestPocket && Entry.AngleDegrees == 30);
		TestTrue(TEXT("Pistol keeps its rounds"), After.Inventory->GetItem(Pistol, Entry) && Entry.Item.LoadedRounds == 4);
		TestTrue(TEXT("Pistol keeps its magazine"), Entry.Item.Magazine && Entry.Item.MagazineId == PistolBefore.Item.MagazineId);
		TestTrue(TEXT("Spare magazine keeps its rounds"), After.Inventory->GetItem(SpareMagazine, Entry) && Entry.Item.GetRounds() == 6);
		TestTrue(TEXT("Chest keeps its sack of rounds"), After.Inventory->GetItem(ChestSack, Entry) && Entry.Item.Quantity == 7 && Entry.PocketId == ChestPocket);
		TestTrue(TEXT("Chest owns its restored storage"), Chest && Chest->GetStoragePocket() == ChestPocket && !Chest->CanRemove());
		TestEqual(TEXT("Carried items are not duplicated"), After.Inventory->GetEntries().Num(), Carried);
		TestTrue(TEXT("Looted backpack is still held"), After.Use->GetHeldId() == Held && After.Inventory->GetItem(Held, Entry) && After.Inventory->IsReserved(Held));
		TestEqual(TEXT("Health"), After.Vitals->GetCurrentHealth(), 60.f);
		TestTrue(TEXT("The water effect continues"), FMath::IsNearlyEqual(After.Vitals->GetStaminaEaseSeconds(), 50.f, 2.f));
		TSet<FGuid> World;
		int32 Count = 0;
		for (TActorIterator<ADroppedItem> It(After.World); It; ++It)
		{
			World.Add(It->GetItem().InstanceId); ++Count;
			if (It->GetItem().InstanceId == FloorSack) TestEqual(TEXT("Loose shells keep their number"), It->GetItem().Quantity, 7);
		}
		TestTrue(TEXT("Loose shells return"), World.Contains(FloorSack));
		TestEqual(TEXT("Exactly the stock and the loose drops exist"), Count, 3);
		TestTrue(TEXT("World items keep their identity"), World.Contains(Stocked) && World.Contains(Dropped));

		// Ending Play destroys the controller before the world announces its shutdown.
		FZoneTravelTestAccess::UseSlot(After.Travel, 0);
		After.Vitals->ApplyDamage(15, false);
		After.PC->Destroy();
	}
	{
		FSession Last(Prefix);
		if (!TestTrue(TEXT("Load after leaving the game"), FZoneTravelTestAccess::Load(Last.Travel, 0))) return false;
		TestEqual(TEXT("Leaving the game saved the latest health"), Last.Vitals->GetCurrentHealth(), 45.f);
		TArray<uint8> Alive, Dead;
		FFileHelper::LoadFileToArray(Alive, *SlotFile(Prefix));
		FZoneTravelTestAccess::UseSlot(Last.Travel, 0);
		Last.Vitals->ApplyDamage(1000, false);
		Last.PC->Destroy();
		FFileHelper::LoadFileToArray(Dead, *SlotFile(Prefix));
		TestTrue(TEXT("Leaving while dead keeps the last living save"), Alive.Num() > 0 && Alive == Dead);
	}
	return !HasAnyErrors();
}

/** Guns were smaller before they had their real size, so older saves hold them where they no longer fit. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZoneLargerItemsTest, "Prototype.Travel.LargerItems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FZoneLargerItemsTest::RunTest(const FString&)
{
	for (const bool bHeld : { false, true })
	{
		FSession Session(TEXT("AutomationCheck_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
		UZoneSave* Data = FZoneTravelTestAccess::Capture(Session.Travel);
		if (!TestNotNull(TEXT("Saved"), Data)) return false;
		const int32 Carried = Data->Entries.Num();
		// As an older save would have it: a rifle, a shotgun and an MP7 on top of other things in the backpack.
		TMap<FName, FGuid> Guns;
		for (const FInventoryItemProfile& Profile : InventoryDemo::AmmoProfiles())
		{
			if (!Profile.Definition->IsGun()) continue;
			auto& Entry = Data->Entries.AddDefaulted_GetRef();
			Entry.Item = FItemInstance::Create(Profile.Definition);
			Entry.ProfileId = Profile.Id;
			Entry.PocketId = TEXT("Backpack");
			Entry.Position = FVector2D(200, 300);
			Guns.Add(Profile.Definition->ItemId, Entry.Item.InstanceId);
		}
		if (bHeld) Data->Held = Guns[TEXT("M4")];
		if (!TestTrue(TEXT("The older save loads"), FZoneTravelTestAccess::Restore(Session.Travel, *Data))) return false;
		TSet<FGuid> Floor;
		for (TActorIterator<ADroppedItem> It(Session.World); It; ++It) Floor.Add(It->GetItem().InstanceId);
		FInventoryEntry Entry;
		int32 Found = 0;
		for (const FInventoryEntry& Saved : Data->Entries)
			Found += Session.Inventory->GetItem(Saved.Item.InstanceId, Entry) != Floor.Contains(Saved.Item.InstanceId);
		TestEqual(TEXT("Every item exists exactly once"), Found, Carried + 3);
		TestTrue(TEXT("The shotgun is on the floor"), Floor.Contains(Guns[TEXT("PumpShotgun")]));
		TestEqual(TEXT("The M4 is on the floor unless it was held"), Floor.Contains(Guns[TEXT("M4")]), !bHeld);
		if (bHeld) TestTrue(TEXT("The M4 stays in the hands"), Session.Use->GetHeldId() == Guns[TEXT("M4")]
			&& Session.Inventory->GetItem(Guns[TEXT("M4")], Entry) && Entry.PocketId == UPlayerItemUseComponent::HandsPocketId());
	}
	return !HasAnyErrors();
}
#endif
