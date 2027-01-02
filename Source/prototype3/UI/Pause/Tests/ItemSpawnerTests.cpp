#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "UI/Pause/SItemSpawner.h"
#include "UI/Pause/SPauseMenu.h"
#include "Core/Characters/prototype3Character.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Items/World/DebugItemDrop.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Gameplay/Player/Vitals/PlayerVitalsComponent.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Slate/WidgetRenderer.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
UWorld* MakeWorld()
{
	const auto Init = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
	auto* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	return World;
}
AActor* MakeBlock(UWorld* World, const FVector& Center, const FVector& HalfSize, ECollisionChannel Type = ECC_WorldStatic)
{
	auto* Actor = World->SpawnActor<AActor>();
	auto* Box = NewObject<UBoxComponent>(Actor);
	Actor->SetRootComponent(Box);
	Box->SetBoxExtent(HalfSize);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Box->SetCollisionObjectType(Type);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->SetWorldLocation(Center);
	Box->RegisterComponent();
	return Actor;
}
void ClearFloor(APawn* Player)
{
	for (const auto& Item : ADroppedItem::FindNearby(Player)) Item->Destroy();
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FItemSpawnerTest, "Prototype.Inventory.ItemSpawner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FItemSpawnerTest::RunTest(const FString&)
{
	auto* World = MakeWorld();
	ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
	auto* Player = World->SpawnActor<ACharacter>(FVector(1000, 1000, 200), FRotator(0, 30, 0));
	auto* Inventory = NewObject<UInventoryComponent>(Player); Inventory->RegisterComponent();
	auto* Vitals = NewObject<UPlayerVitalsComponent>(Player); Vitals->RegisterComponent();
	Vitals->InitializeVitals(100, 100, 50, .25f);
	auto* Use = NewObject<UPlayerItemUseComponent>(Player); Use->bSpawnTestSpikes = false; Use->RegisterComponent();
	Player->DispatchBeginPlay();
	const FVector Feet = Player->GetActorLocation() - FVector(0, 0, Player->GetSimpleCollisionHalfHeight());
	const FVector Forward = Player->GetActorForwardVector();
	MakeBlock(World, Feet - FVector(0, 0, 10), FVector(600, 600, 10));

	// The list comes from the assets, and every one of them works.
	const auto Items = DebugItemDrop::FindItems();
	TestTrue(TEXT("The project's items are found"), Items.Num() >= 23);
	const int32 Carried = Inventory->GetEntries().Num();
	for (UItemDefinition* Definition : Items)
	{
		const FString Name = Definition->ItemId.ToString();
		FString Error;
		const auto* Dropped = DebugItemDrop::Drop(Definition, Player, Error);
		if (!TestNotNull(*FString::Printf(TEXT("%s drops (%s)"), *Name, *Error), Dropped)) continue;
		const FItemInstance& Item = Dropped->GetItem();
		FVector HalfExtent;
		ADroppedItem::GetWorldHalfExtent(Definition, HalfExtent);
		TestTrue(*(Name + TEXT(" can be picked up")), Dropped->CanInteract(Player) && Inventory->FindProfile(Definition)->Id == Dropped->GetInventoryProfileId());
		TestTrue(*(Name + TEXT(" lies in front")), FVector::DotProduct((Dropped->GetActorLocation() - Feet).GetSafeNormal2D(), Forward) > .6);
		TestTrue(*(Name + TEXT(" rests on the floor")), FMath::IsNearlyEqual(Dropped->GetActorLocation().Z - HalfExtent.Z, Feet.Z, 4.));
		if (Definition->IsGun() || Definition->Ammo.Role != EAmmoRole::None)
			TestTrue(*(Name + TEXT(" comes full")), Item.GetCapacity() > 0 && Item.GetRounds() == Item.GetCapacity());
		ClearFloor(Player);
	}
	TestEqual(TEXT("Dropping leaves the player's own items alone"), Inventory->GetEntries().Num(), Carried);

	// Filter, then click the same item repeatedly.
	const auto Spawner = SNew(SItemSpawner).Player(Player);
	Spawner->SetOpen(true);
	TestEqual(TEXT("Everything is listed at first"), Spawner->GetShown().Num(), Items.Num());
	Spawner->Filter(TEXT("  GUN "));
	TestTrue(TEXT("A group word lists guns"), Spawner->GetShown().Num() >= 4 && !Spawner->GetShown().ContainsByPredicate([](const UItemDefinition* D)
		{ return !D->IsGun() && !D->DisplayName.ToString().Contains(TEXT("gun")); }));
	Spawner->Filter(TEXT("nothing like this"));
	TestTrue(TEXT("No match lists nothing"), Spawner->GetShown().IsEmpty());
	Spawner->Filter(TEXT("mp7"));
	if (!TestTrue(TEXT("A gun is found by name, ahead of its magazine"), !Spawner->GetShown().IsEmpty() && Spawner->GetShown()[0]->IsGun())) return false;
	for (int32 Number = 0; Number < 8; ++Number) Spawner->Drop(Spawner->GetShown()[0]);
	const auto Several = ADroppedItem::FindNearby(Player);
	TestEqual(TEXT("Every click drops one more"), Several.Num(), 8);
	for (int32 A = 0; A < Several.Num(); ++A)
		for (int32 B = A + 1; B < Several.Num(); ++B)
			TestTrue(TEXT("Repeated drops lie apart"), FVector::Dist(Several[A]->GetActorLocation(), Several[B]->GetActorLocation()) >= 39);
	for (int32 Number = 0; Number < 30; ++Number) Spawner->Drop(Spawner->GetShown()[0]);
	TestEqual(TEXT("A crowded floor still takes more, within reach"), ADroppedItem::FindNearby(Player).Num(), 38);
	ClearFloor(Player);

	auto* Unfinished = NewObject<UItemDefinition>(GetTransientPackage());
	TestFalse(TEXT("An unfinished item explains itself"), DebugItemDrop::GetProblem(Unfinished, Inventory).IsEmpty());
	FString Error;
	TestNull(TEXT("An unfinished item is not dropped"), DebugItemDrop::Drop(Unfinished, Player, Error));
	TestNull(TEXT("No player, no drop"), DebugItemDrop::Drop(Items[0], nullptr, Error));

	// A wall close in front: nothing may appear in it or behind it. A door is movable, so it is not level geometry.
	FVector Longest = FVector::ZeroVector;
	for (const UItemDefinition* Definition : Items)
	{
		FVector HalfExtent;
		ADroppedItem::GetWorldHalfExtent(Definition, HalfExtent);
		if (HalfExtent.X > Longest.X) Longest = HalfExtent;
	}
	for (const ECollisionChannel Type : { ECC_WorldStatic, ECC_WorldDynamic })
	{
		auto* Wall = MakeBlock(World, FVector(Feet.X, Feet.Y, Feet.Z + 150) + Forward * 90, FVector(10, 400, 150), Type);
		Wall->SetActorRotation(Player->GetActorRotation());
		for (int32 Number = 0; Number < 12; ++Number)
		{
			const FTransform Place = DebugItemDrop::FindPlace(Player, Longest);
			TestTrue(TEXT("Stays on the player's side of a wall"), FVector::DotProduct(Place.GetLocation() - Feet, Forward) < 80 - Longest.Y);
			DebugItemDrop::Drop(Items[Number], Player, Error);
		}
		ClearFloor(Player);
		Wall->Destroy();
	}

	// Walls on every side leave only the player's own place.
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const FRotator Turn(0, 30 + Side * 90, 0);
		MakeBlock(World, FVector(Feet.X, Feet.Y, Feet.Z + 150) + Turn.Vector() * 60, FVector(10, 80, 150))->SetActorRotation(Turn);
	}
	const FVector Corner = DebugItemDrop::FindPlace(Player, Longest).GetLocation();
	TestTrue(TEXT("Lands at the feet when boxed in"), FVector::Dist2D(Corner, Feet) < 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FItemSpawnerMenuTest, "Prototype.Inventory.ItemSpawnerMenu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FItemSpawnerMenuTest::RunTest(const FString&)
{
	// The real player, through the real menu. Pictures need -InventoryCapture with a rendering RHI.
	const bool bPictures = FParse::Param(FCommandLine::Get(), TEXT("InventoryCapture"));
	auto* World = MakeWorld();
	ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	UClass* Type = LoadClass<Aprototype3Character>(nullptr, TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter.BP_FirstPersonCharacter_C"));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Player = World->SpawnActor<Aprototype3Character>(Type, FVector(0, 0, 200), FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("Player Blueprint spawns"), Player)) return false;
	if (!Player->HasActorBegunPlay()) Player->DispatchBeginPlay();
	MakeBlock(World, FVector(0, 0, 190 - Player->GetSimpleCollisionHalfHeight()), FVector(600, 600, 10));
	const auto Menu = SNew(SPauseMenu).SaveControls(false).DebugPlayer(Player);
	auto Capture = [&](const TCHAR* Filename)
	{
		if (!bPictures) return;
		FWidgetRenderer Renderer(true);
		for (int32 I = 0; I < 3; ++I) Renderer.DrawWidget(Menu, FVector2D(1280, 900));
		TStrongObjectPtr<UTextureRenderTarget2D> Target(Renderer.DrawWidget(Menu, FVector2D(1280, 900)));
		TArray<FColor> Pixels;
		FReadSurfaceDataFlags ReadFlags;
		ReadFlags.SetLinearToGamma(false);
		if (!TestTrue(TEXT("UI pixels readable"), Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, ReadFlags))) return;
		// The renderer encodes display gamma twice; undo one so that dark colors are true to the screen.
		for (FColor& Pixel : Pixels) Pixel = FLinearColor(Pixel).ToFColor(false);
		TArray64<uint8> PNG;
		FImageUtils::PNGCompressImageArray(1280, 900, Pixels, PNG);
		TestTrue(TEXT("Screenshot saved"), FFileHelper::SaveArrayToFile(PNG, *(FPaths::ProjectSavedDir() / TEXT("InventoryVerification") / Filename)));
	};
	Menu->ShowOptions(); Menu->ShowCategory(EOptionsCategory::Debug);
	Capture(TEXT("items-closed.png"));
	const auto Spawner = Menu->GetItemSpawner();
	if (!TestTrue(TEXT("Debug has the item list"), Spawner.IsValid())) return false;
	Spawner->SetOpen(true); Capture(TEXT("items-open.png"));
	Spawner->Filter(TEXT("mag")); Spawner->Drop(Spawner->GetShown()[0]); Spawner->Drop(Spawner->GetShown()[0]);
	Capture(TEXT("items-filter.png"));
	TestEqual(TEXT("Two magazines lie within the player's reach"), ADroppedItem::FindNearby(Player).Num(), 2);

	// Guns too large for the backpack still drop, and go from the floor into the hands.
	auto* Use = Player->FindComponentByClass<UPlayerItemUseComponent>();
	auto* Settings = GetMutableDefault<UInventoryInputSettings>();
	TGuardValue<bool> ReplaceSetting(Settings->bAllowItemReplace, true);
	const TArray<UItemDefinition*> Items = DebugItemDrop::FindItems();
	for (const FName Id : { FName(TEXT("M4")), FName(TEXT("PumpShotgun")) })
	{
		const FString Name = Id.ToString();
		auto* const* Gun = Items.FindByPredicate([Id](const UItemDefinition* D) { return D->ItemId == Id; });
		FString Error;
		auto* Dropped = Gun ? DebugItemDrop::Drop(*Gun, Player, Error) : nullptr;
		if (!TestNotNull(*(Name + TEXT(" drops ") + Error), Dropped)) continue;
		const FGuid Instance = Dropped->GetItem().InstanceId;
		FVector2D Space;
		TestTrue(*(Name + TEXT(" goes into the hands")), Use->PickUpToHands(Dropped, false) && Use->GetHeldId() == Instance);
		TestFalse(*(Name + TEXT(" does not fit the backpack")), Use->Inventory->FindSpace(Instance, TEXT("Backpack"), Space));
	}
	Menu->Search(TEXT("spawn item"));
	TestTrue(TEXT("The settings search finds the list"), !Menu->FindSettings(TEXT("spawn item")).IsEmpty());
	return true;
}
#endif
