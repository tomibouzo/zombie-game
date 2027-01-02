#include "Gameplay/Items/World/DebugItemDrop.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Items/ItemInstance.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Modules/ModuleManager.h"

namespace
{
/** Items closer together than this are hard to tell apart on the floor. */
constexpr double Spacing = 40;
/** The floor may be this much above or below the player's feet: steps, but not tables or ledges. */
constexpr double MaxStep = 50;

/** Rests the item on the floor at Point. False when something is in the way or the player could not reach or see it. */
bool RestAt(const UWorld& World, const APawn& Player, const FVector& Point, const FRotator& Turn, const FVector& HalfExtent, FVector& OutLocation)
{
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(DebugItemDrop), false, &Player);
	const FCollisionObjectQueryParams Solid(ECC_WorldStatic);
	const FVector Eye = Player.GetActorLocation();
	const double FeetZ = Eye.Z - Player.GetSimpleCollisionHalfHeight();
	FHitResult Floor;
	if (!World.LineTraceSingleByObjectType(Floor, FVector(Point.X, Point.Y, Eye.Z), FVector(Point.X, Point.Y, FeetZ - MaxStep), Solid, Query)
		|| Floor.bStartPenetrating || Floor.ImpactNormal.Z < .7 || Floor.ImpactPoint.Z > FeetZ + MaxStep) return false;
	// A long item on a slope has to start higher. It settles when the game continues.
	const double Lift = 2 + HalfExtent.Size2D() * Floor.ImpactNormal.Size2D() / Floor.ImpactNormal.Z;
	OutLocation = Floor.ImpactPoint + FVector(0, 0, HalfExtent.Z + Lift);
	if (FVector::Dist(OutLocation, FVector(Eye.X, Eye.Y, FeetZ)) > GetDefault<ADroppedItem>()->GetPickupRadius()) return false;
	// Visibility also covers doors and furniture that can move, which are not level geometry.
	const FCollisionShape Box = FCollisionShape::MakeBox(HalfExtent);
	FHitResult Blocker;
	return !World.LineTraceSingleByObjectType(Blocker, Eye, OutLocation, Solid, Query)
		&& !World.LineTraceSingleByChannel(Blocker, Eye, OutLocation, ECC_Visibility, Query)
		&& !World.OverlapAnyTestByObjectType(OutLocation, Turn.Quaternion(), Solid, Box, Query)
		&& !World.OverlapBlockingTestByChannel(OutLocation, Turn.Quaternion(), ECC_Visibility, Box, Query);
}
}

TArray<UItemDefinition*> DebugItemDrop::FindItems()
{
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	// The editor may still be looking through the project's files.
	Registry.ScanPathsSynchronous({ TEXT("/Game/Items") });
	TArray<FAssetData> Assets;
	Registry.GetAssetsByClass(UItemDefinition::StaticClass()->GetClassPathName(), Assets, true);
	TArray<UItemDefinition*> Items;
	for (const FAssetData& Asset : Assets)
		if (Asset.PackageName.ToString().StartsWith(TEXT("/Game/")))
			if (auto* Definition = Cast<UItemDefinition>(Asset.GetAsset())) Items.Add(Definition);
	Items.Sort([](const UItemDefinition& A, const UItemDefinition& B) { return A.DisplayName.ToString() < B.DisplayName.ToString(); });
	return Items;
}

FString DebugItemDrop::GetProblem(const UItemDefinition* Definition, const UInventoryComponent* Inventory)
{
	FVector HalfExtent;
	if (!Definition || !Definition->IsValidDefinition()) return TEXT("Item data is incomplete");
	if (!ADroppedItem::GetWorldHalfExtent(Definition, HalfExtent)) return TEXT("No floor model yet");
	if (Inventory && !Inventory->FindProfile(Definition)) return TEXT("No backpack shape yet");
	return FString();
}

FTransform DebugItemDrop::FindPlace(APawn* Player, const FVector& HalfExtent)
{
	const UWorld& World = *Player->GetWorld();
	const double Yaw = Player->GetActorRotation().Yaw;
	// Lying across the view shows an item's outline best.
	const FRotator Turn(0, Yaw + 90, 0);
	TArray<FVector> Taken;
	for (TActorIterator<ADroppedItem> It(&World); It; ++It) Taken.Add(It->GetActorLocation());
	// In front first, near to far, then at the sides and behind.
	TOptional<FVector> Shared;
	double SharedRoom = -1;
	for (const TArray<double>& Angles : { TArray<double>{ 0, 25, -25, 50, -50 }, TArray<double>{ 85, -85, 120, -120, 180 } })
	{
		for (const double Distance : { 110., 155., 200., 75. })
			for (const double Angle : Angles)
			{
				FVector Location;
				const FVector Point = Player->GetActorLocation() + FRotator(0, Yaw + Angle, 0).Vector() * Distance;
				if (!RestAt(World, *Player, Point, Turn, HalfExtent, Location)) continue;
				double Room = MAX_dbl;
				for (const FVector& Other : Taken) Room = FMath::Min(Room, FVector::Dist(Other, Location));
				if (Room >= Spacing) return FTransform(Turn, Location);
				if (Room > SharedRoom) { SharedRoom = Room; Shared = Location; }
			}
		// Once the floor in front is full, items there may overlap rather than land behind the player.
		if (Shared) return FTransform(Turn, *Shared);
	}
	// Nothing is free around the player, whose own place always is.
	return FTransform(Turn, Player->GetActorLocation() + FVector(0, 0, HalfExtent.Z + 3 - Player->GetSimpleCollisionHalfHeight()));
}

ADroppedItem* DebugItemDrop::Drop(UItemDefinition* Definition, APawn* Player, FString& Error)
{
	const auto* Inventory = IsValid(Player) ? Player->FindComponentByClass<UInventoryComponent>() : nullptr;
	if (!Inventory || !Player->GetWorld()) { Error = TEXT("There is no player to drop items for."); return nullptr; }
	Error = GetProblem(Definition, Inventory);
	if (!Error.IsEmpty()) return nullptr;
	const bool bRounds = Definition->Ammo.Role == EAmmoRole::Rounds;
	FItemInstance Item = FItemInstance::Create(Definition, bRounds ? Definition->MaxStackSize : 1);
	if (Definition->Ammo.Role == EAmmoRole::Magazine) Item.SetRounds(Item.GetCapacity());
	FVector HalfExtent;
	ADroppedItem::GetWorldHalfExtent(Definition, HalfExtent);
	auto* Dropped = ADroppedItem::RestoreWorldItem(Player->GetWorld(), Item, Inventory->FindProfile(Definition)->Id, FindPlace(Player, HalfExtent));
	if (!Dropped) Error = TEXT("Could not create the item.");
	return Dropped;
}
