#include "Gameplay/Player/Inventory/InventoryTestPile.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "UI/Inventory/InventoryDemoData.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Algo/StableSort.h"
#include "Misc/Paths.h"

AInventoryTestPile::AInventoryTestPile()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = .1f;
}

bool AInventoryTestPile::SpawnForPlayer(APawn* Player)
{
	if (bSpawnAttempted || !IsValid(Player) || Player->GetWorld() != GetWorld()) return false;
	auto* Inventory = Player->FindComponentByClass<UInventoryComponent>();
	if (!Inventory || Inventory->GetPockets().IsEmpty()) return false;
	bSpawnAttempted = true;
	SetActorTickEnabled(false);
	Catalog = NewObject<UInventoryComponent>(this);
	if (!InventoryDemo::Populate(Catalog)) return false;
	TArray<FInventoryItemProfile> Profiles;
	TSet<FName> Types;
	for (const auto& Entry : Catalog->GetEntries())
	{
		const FName Type = Entry.Item.Definition->ItemId;
		if (!Type.ToString().StartsWith(TEXT("Demo_")) && !Types.Contains(Type))
		{
			FInventoryItemProfile Profile, Existing;
			if (Catalog->GetProfile(Entry.ProfileId, Profile))
			{
				if (!Inventory->GetProfile(Profile.Id, Existing)) Inventory->RegisterProfile(Profile);
				if (Inventory->GetProfile(Profile.Id, Existing) && Existing.Definition == Profile.Definition)
				{ Profiles.Add(Profile); Types.Add(Type); }
			}
		}
		FItemInstance Removed; Catalog->RemoveItem(Entry.Item.InstanceId, Removed);
	}
	for (const FInventoryItemProfile& Profile : InventoryDemo::AmmoProfiles())
	{
		FInventoryItemProfile Existing;
		if (!Inventory->GetProfile(Profile.Id, Existing)) Inventory->RegisterProfile(Profile);
		Catalog->RegisterProfile(Profile);
		Profiles.Add(Profile);
	}
	if (Profiles.IsEmpty()) return false;
	FInventoryPocket Staging; Staging.Id = TEXT("FloorPileStaging"); Staging.Size = FVector2D(1400);
	Catalog->AddPocket(Staging);
	FRandomStream Random(RandomSeed);
	const FVector Feet = Player->GetActorLocation() - FVector(0,0,Player->GetSimpleCollisionHalfHeight());
	const FVector Forward = Player->GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = Player->GetActorRightVector().GetSafeNormal2D();
	const FVector Center = Feet + Forward * 120 - Right * 70;
	const int32 Count = FMath::Clamp(ItemCount, 23, 128);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(InventoryTestPile), false, Player);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Include every existing item type, then fill the remainder randomly.
		const auto& Profile = Profiles[Index < Profiles.Num() ? Index : Random.RandRange(0, Profiles.Num()-1)];
		const float Angle = Random.FRandRange(0,2*PI), Radius = 70 * FMath::Sqrt(Random.FRand());
		const FVector Point = Center + Forward * (FMath::Cos(Angle)*Radius) + Right * (FMath::Sin(Angle)*Radius);
		FHitResult Floor;
		if (!GetWorld()->LineTraceSingleByObjectType(Floor, Point+FVector(0,0,120), Point-FVector(0,0,600),
			FCollisionObjectQueryParams(ECC_WorldStatic), Query) || Floor.bStartPenetrating || Floor.ImpactNormal.Z < .7f) continue;
		const auto Item = FItemInstance::Create(Profile.Definition,
			Profile.Definition->Ammo.Role == EAmmoRole::Rounds ? Random.RandRange(4, FMath::Min(12, Profile.Definition->MaxStackSize)) : 1);
		if (Catalog->AddItem(Item, Profile.Id, Staging.Id, Staging.Size * .5, 0) != EInventoryResult::Success) continue;
		FString Error;
		auto* Dropped = ADroppedItem::DropFromInventory(Catalog, Item.InstanceId, Player, Error);
		if (Dropped)
		{
			Dropped->SetActorLocationAndRotation(Floor.ImpactPoint+FVector(0,0,45), FRotator(0,Random.FRandRange(0,360),0),
				false,nullptr,ETeleportType::TeleportPhysics);
			SpawnedItems.Add(Dropped);
		}
		else { FItemInstance Removed; Catalog->RemoveItem(Item.InstanceId, Removed); }
	}
	if (SpawnedItems.Num() != Count)
		UE_LOG(LogTemp, Warning, TEXT("Inventory test pile created %d of %d items; check nearby static floor and item assets."), SpawnedItems.Num(), Count);
	return SpawnedItems.Num() == Count;
}

namespace
{
/** Within reach in the given direction. Anything that would start inside a wall appears at the player's feet instead. */
bool DropNear(APawn& Player, UInventoryComponent& Inventory, const FInventoryItemProfile& Profile, float Yaw, int32 Quantity)
{
	FInventoryItemProfile Existing;
	if (!Inventory.GetProfile(Profile.Id, Existing)) Inventory.RegisterProfile(Profile);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(DropNear), false, &Player);
	const FVector Eye = Player.GetActorLocation();
	FVector Place = Eye + FRotator(0, Player.GetActorRotation().Yaw + Yaw, 0).Vector() * 110;
	FHitResult Wall;
	if (Player.GetWorld()->SweepSingleByObjectType(Wall, Eye, Place, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic),
		FCollisionShape::MakeSphere(20), Query)) Place = Eye + (Place - Eye) * .25f;
	return ADroppedItem::SpawnWorldItem(Player.GetWorld(), Profile, FTransform(FRotator(0, Yaw * 2, 0), Place), Quantity) != nullptr;
}
}

int32 AInventoryTestPile::DropGunKit(APawn* Player)
{
	auto* Inventory = IsValid(Player) ? Player->FindComponentByClass<UInventoryComponent>() : nullptr;
	if (!Inventory || !Player->GetWorld()) return 0;
	int32 Dropped = 0, Index = 0;
	const auto Profiles = InventoryDemo::AmmoProfiles();
	for (const FInventoryItemProfile& Profile : Profiles)
		Dropped += DropNear(*Player, *Inventory, Profile, 360.f * Index++ / Profiles.Num(),
			Profile.Definition->Ammo.Role == EAmmoRole::Rounds ? FMath::Min(10, Profile.Definition->MaxStackSize) : 1);
	return Dropped;
}

int32 AInventoryTestPile::DropLargeGuns(APawn* Player)
{
	auto* Inventory = IsValid(Player) ? Player->FindComponentByClass<UInventoryComponent>() : nullptr;
	const auto* Backpack = Inventory ? Inventory->GetPockets().FindByPredicate([](const FInventoryPocket& Pocket) { return Pocket.Id == TEXT("Backpack"); }) : nullptr;
	if (!Backpack || !Player->GetWorld()) return 0;
	const FVector2D Size = Backpack->Size;
	int32 Dropped = 0;
	for (const FInventoryItemProfile& Profile : InventoryDemo::AmmoProfiles())
		if (Profile.Definition->IsGun() && Profile.IsTooLongFor(Size)) Dropped += DropNear(*Player, *Inventory, Profile, Dropped % 2 ? 35 : -35, 1);
	return Dropped;
}

bool AInventoryTestPile::StartsWithGuns()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return !GIsAutomationTesting && FPaths::FileExists(FPaths::ProjectSavedDir() / TEXT("StartWithGuns.txt"));
#endif
}

bool AInventoryTestPile::GiveGuns(UInventoryComponent& Inventory, FName Backpack, TConstArrayView<FName> QuickPockets)
{
	bool bAllFit = true;
	TArray<FInventoryItemProfile> Profiles = InventoryDemo::AmmoProfiles();
	// The longest guns go in first, while the backpack still has long gaps.
	Algo::StableSortBy(Profiles, [](const FInventoryItemProfile& Profile) { return Profile.Definition->IsGun() ? -Profile.Definition->MassKg : 0; });
	for (const FInventoryItemProfile& Profile : Profiles)
	{
		const UItemDefinition& Definition = *Profile.Definition;
		const bool bMagazine = Definition.Ammo.Role == EAmmoRole::Magazine;
		if (!Definition.IsGun() && !bMagazine && Definition.Ammo.Role != EAmmoRole::Box) continue;
		// The largest guns are only carried in the hands. DropLargeGuns puts them on the floor.
		const FInventoryPocket* Bag = Inventory.GetPockets().FindByPredicate([&](const FInventoryPocket& P) { return P.Id == Backpack; });
		if (Bag && Definition.IsGun() && Profile.IsTooLongFor(Bag->Size)) continue;
		int32 Owned = 0;
		for (const FInventoryEntry& Entry : Inventory.GetEntries()) Owned += Entry.Item.Definition == Profile.Definition;
		for (int32 Number = Owned; Number < (Definition.IsGun() ? 1 : 2); ++Number)
		{
			const FItemInstance Item = FItemInstance::Create(Profile.Definition);
			bool bPlaced = false;
			auto TryPocket = [&](FName Id)
			{
				const FInventoryPocket* Pocket = Inventory.GetPockets().FindByPredicate([&](const FInventoryPocket& P) { return P.Id == Id; });
				if (!Pocket) return;
				for (const double Angle : { 0., 90. })
					for (double Y = 0; Y <= Pocket->Size.Y && !bPlaced; Y += 4)
						for (double X = 0; X <= Pocket->Size.X && !bPlaced; X += 4)
							bPlaced = Inventory.AddItem(Item, Profile.Id, Id, FVector2D(X, Y), Angle) == EInventoryResult::Success;
			};
			// Guns reload from the pockets only, so magazines go there.
			if (!bMagazine) TryPocket(Backpack);
			else for (const FName Id : QuickPockets) if (!bPlaced) TryPocket(Id);
			if (!bPlaced) UE_LOG(LogTemp, Error, TEXT("Testing item %s could not fit in the player inventory."), *Definition.ItemId.ToString());
			if (bPlaced && bMagazine) Inventory.SetLoadedRounds(Item.InstanceId, Number == 1 ? Definition.Ammo.Capacity : 0);
			bAllFit &= bPlaced;
		}
	}
	return bAllFit;
}

void AInventoryTestPile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	WaitSeconds += DeltaSeconds;
	auto* Controller = GetWorld()->GetFirstPlayerController();
	if (Controller && Controller->IsLocalPlayerController()) SpawnForPlayer(Controller->GetPawn());
	if (!bSpawnAttempted && WaitSeconds >= 10)
	{
		SetActorTickEnabled(false);
		UE_LOG(LogTemp, Warning, TEXT("Inventory test pile could not find an initialized local player within 10 seconds."));
	}
}
