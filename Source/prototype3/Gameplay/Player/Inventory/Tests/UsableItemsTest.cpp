#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Gameplay/Player/Vitals/PlayerVitalsComponent.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUsableItemsTest, "Prototype.Inventory.UsableItems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUsableItemsTest::RunTest(const FString&)
{
	const auto Init = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	auto Block = [World](const FVector& Location, const FVector& Scale)
	{
		auto* Actor = World->SpawnActor<AStaticMeshActor>(Location, FRotator::ZeroRotator);
		Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Actor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Actor->GetStaticMeshComponent()->SetCollisionObjectType(ECC_WorldStatic);
		Actor->SetActorScale3D(Scale);
	};
	Block(FVector(0, 0, -50), FVector(100, 100, 1));
	auto* Player = World->SpawnActor<ACharacter>(FVector(0, 0, 100), FRotator::ZeroRotator);
	auto* Camera = NewObject<UCameraComponent>(Player);
	Camera->SetupAttachment(Player->GetRootComponent());
	Camera->SetRelativeLocation(FVector(0, 0, 60));
	Camera->RegisterComponent();
	auto* Inventory = NewObject<UInventoryComponent>(Player); Inventory->RegisterComponent();
	auto* Vitals = NewObject<UPlayerVitalsComponent>(Player); Vitals->RegisterComponent();
	Vitals->InitializeVitals(100, 100, 50, .25f);
	auto* Use = NewObject<UPlayerItemUseComponent>(Player);
	Use->bSpawnTestSpikes = false; Use->RegisterComponent();
	if (!Use->HasBegunPlay()) Player->DispatchBeginPlay();
	if (!TestNotNull(TEXT("Inventory ready"), Use->Inventory.Get())) return false;

	auto Find = [&](FName Id)
	{
		for (const FInventoryEntry& Entry : Inventory->GetEntries()) if (Entry.Item.Definition->ItemId == Id) return Entry.Item.InstanceId;
		return FGuid();
	};
	auto Owned = [&](const FGuid& Id) { FInventoryEntry Entry; return Inventory->GetItem(Id, Entry); };
	auto Run = [&](float Seconds) { for (float Time = 0; Time < Seconds; Time += 1.f / 60.f) { ++GFrameCounter; World->Tick(LEVELTICK_All, 1.f / 60.f); } };

	const FGuid Beans = Find(TEXT("CannedBeans"));
	if (!TestTrue(TEXT("Beans in hands"), Use->EquipToHands(Beans))) return false;
	Use->PressItemAction(true);
	TestFalse(TEXT("Full health does not waste food"), Use->IsUsing());
	TestFalse(TEXT("The player is told why"), Use->GetNotice().IsEmpty());
	Vitals->ApplyDamage(50);
	Use->PressItemAction(true);
	TestTrue(TEXT("Eating starts when hurt"), Use->IsUsing());
	Use->Advance(3.9f);
	TestEqual(TEXT("Nothing heals before the end"), Vitals->GetCurrentHealth(), 50.f);
	Use->ReleaseItemAction(true);
	TestTrue(TEXT("Stopping early keeps the food"), Owned(Beans) && Use->GetHeldId() == Beans);
	Use->PressItemAction(true); Use->Advance(4.f);
	TestEqual(TEXT("Food heals 15"), Vitals->GetCurrentHealth(), 65.f);
	TestTrue(TEXT("Food is eaten once"), !Owned(Beans) && !Use->HasHeldItem());

	const FGuid Water = Find(TEXT("WaterBottle"));
	Vitals->DrainStamina(100);
	TestTrue(TEXT("Exhausted"), Vitals->IsStaminaExhausted());
	if (!TestTrue(TEXT("Water in hands"), Use->EquipToHands(Water))) return false;
	Use->PressItemAction(true); Use->Advance(2.5f);
	TestEqual(TEXT("Water refills stamina"), Vitals->GetCurrentStamina(), 100.f);
	TestFalse(TEXT("Water ends exhaustion"), Vitals->IsStaminaExhausted());
	TestEqual(TEXT("Water does not heal"), Vitals->GetCurrentHealth(), 65.f);
	TestFalse(TEXT("The bottle is used up"), Owned(Water));
	Vitals->DrainStamina(20);
	TestEqual(TEXT("Running costs half while refreshed"), Vitals->GetCurrentStamina(), 90.f);
	Vitals->RestoreVitals(65, 100, false, .2f);
	Run(.3f);
	Vitals->DrainStamina(20);
	TestEqual(TEXT("The effect runs out"), Vitals->GetCurrentStamina(), 80.f);

	const FGuid Scrap = Find(TEXT("ScrapMetal"));
	auto Take = [&]
	{
		Use->BeginOpenBackpack(false); Use->Advance(1.f);
		const bool bTaken = Use->EquipToHands(Scrap);
		Use->CloseBackpack();
		return bTaken;
	};
	if (!TestTrue(TEXT("Scrap in hands"), Take())) return false;
	TestTrue(TEXT("Throw consumes the primary action"), Use->PressItemAction(false));
	TestTrue(TEXT("Thrown scrap leaves the inventory"), !Owned(Scrap) && !Use->HasHeldItem());
	ADroppedItem* Floor = nullptr;
	int32 Count = 0;
	for (TActorIterator<ADroppedItem> It(World); It; ++It) { Floor = *It; ++Count; }
	if (!TestEqual(TEXT("Exactly one piece exists"), Count, 1)) return false;
	TestTrue(TEXT("The thrown piece keeps its identity"), Floor->GetItem().InstanceId == Scrap);
	TestTrue(TEXT("It reports its first impact"), Floor->GetBody()->BodyInstance.bNotifyRigidBodyCollision);
	Run(3.f);
	TestTrue(TEXT("It lands well ahead of the player"), Floor->GetActorLocation().X > 400);
	TestTrue(TEXT("It rests on the floor"), Floor->GetActorLocation().Z > 0 && Floor->GetActorLocation().Z < 30);
	TestFalse(TEXT("Only the first impact makes noise"), Floor->GetBody()->BodyInstance.bNotifyRigidBodyCollision);
	Player->SetActorLocation(Floor->GetActorLocation() + FVector(0, 0, 90));
	TestTrue(TEXT("It can be picked up and used again"), Use->PickUpToHands(Floor) && Use->GetHeldId() == Scrap);

	// Throwing with the face against a wall keeps the piece on this side of it.
	Player->SetActorLocation(FVector(0, 0, 100));
	Block(FVector(45, 0, 200), FVector(.1, 10, 6));
	TestTrue(TEXT("Thrown at a wall"), Use->ThrowHeld());
	Run(2.f);
	for (TActorIterator<ADroppedItem> It(World); It; ++It) TestTrue(TEXT("It does not pass through the wall"), It->GetActorLocation().X < 45);
	return !HasAnyErrors();
}
#endif
