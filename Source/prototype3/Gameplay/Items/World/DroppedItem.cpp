#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "Core/Characters/prototype3Character.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AISense_Hearing.h"
#include "Sound/SoundBase.h"

namespace
{
// TEMPORARY until the stealth rework: multiplies each zombie's hearing radius (700 cm gives about 15 m).
constexpr float ThrownImpactLoudness = 2.2f;
// Provisional centimetres, deliberately independent of the inventory's logical silhouettes.
struct FPlaceholder
{
	FName Id;
	FVector Size;
	bool bCylinder;
	FLinearColor Color;
	FRotator RestingRotation = FRotator::ZeroRotator;
	FVector RestingSize() const { return RestingRotation.RotateVector(Size).GetAbs(); }
};
const FPlaceholder Placeholders[] = {
	{TEXT("Bandage"), FVector(12, 8, 4), false, FLinearColor(0.62f, 0.56f, 0.44f)},
	{TEXT("CannedBeans"), FVector(8, 8, 11), true, FLinearColor(0.12f, 0.4f, 0.06f)},
	{TEXT("WaterBottle"), FVector(7, 7, 22), true, FLinearColor(0.03f, 0.3f, 0.8f)},
	{TEXT("Knife"), FVector(26, 4, 2), false, FLinearColor(0.35f, 0.4f, 0.5f)},
	{TEXT("Pistol"), FVector(22, 4, 14), false, FLinearColor(0.04f, 0.06f, 0.1f), FRotator(0, 0, 90)},
	{TEXT("Flashlight"), FVector(6, 6, 20), true, FLinearColor(0.9f, 0.22f, 0.02f), FRotator(0, 0, 90)},
	{TEXT("Jacket"), FVector(46, 35, 5), false, FLinearColor(0.2f, 0.35f, 0.08f)},
	{TEXT("SmallBackpack"), FVector(30, 20, 40), false, FLinearColor(0.5f, 0.12f, 0.05f)},
	{TEXT("ScrapMetal"), FVector(20, 14, 2), false, FLinearColor(0.2f, 0.23f, 0.28f)}
};
const FPlaceholder* FindPlaceholder(FName Id)
{
	for (const auto& Spec : Placeholders) if (Spec.Id == Id) return &Spec;
	return nullptr;
}
FTransform DropTransform(APawn* Player, const FPlaceholder& Spec)
{
	FVector Location = Player->GetActorLocation();
	Location.Z += -Player->GetSimpleCollisionHalfHeight() + Spec.RestingSize().Z * 0.5 + 3;
	return FTransform(FRotator(0, Player->GetActorRotation().Yaw, 0), Location);
}
}

ADroppedItem::ADroppedItem()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->SetBoxExtent(FVector(5));
	Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Body->SetCollisionObjectType(ECC_PhysicsBody);
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Body->SetGenerateOverlapEvents(false);
	Body->SetCanEverAffectNavigation(false);
	Body->SetEnableGravity(true);
	Body->BodyInstance.bUseCCD = true;
	Body->SetLinearDamping(0.1f);
	Body->SetAngularDamping(0.8f);

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ItemName"));
	Label->SetupAttachment(Body);
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextCenter);
	Label->SetWorldSize(5.f);
	Label->SetTextRenderColor(FColor(255, 235, 160));
	Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Label->SetCanEverAffectNavigation(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	CubeMesh = Cube.Object;
	CylinderMesh = Cylinder.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	PlaceholderMaterial = Material.Object;
	static ConstructorHelpers::FObjectFinder<USoundBase> Impact(TEXT("/Game/Items/Audio/S_ScrapMetal_Impact.S_ScrapMetal_Impact"));
	ImpactSound = Impact.Object;
}

bool ADroppedItem::Initialize(const FItemInstance& InItem, FName ProfileId)
{
	if (!InItem.IsValid() || !CubeMesh || !CylinderMesh || !PlaceholderMaterial) return false;
	const FPlaceholder* Spec = FindPlaceholder(InItem.Definition->ItemId);
	if (!Spec) return false;
	Item = InItem;
	InventoryProfileId = ProfileId;
	Body->SetBoxExtent(Spec->RestingSize() * 0.5);
	Label->SetText(InItem.Definition->DisplayName);
	Label->SetRelativeLocation(FVector(0, 0, Spec->RestingSize().Z * 0.5 + 7));
	return !AddModel(this, Body, NAME_None, Spec->Id, FTransform(Spec->RestingRotation)).IsEmpty();
}

TArray<UStaticMeshComponent*> ADroppedItem::AddModel(AActor* Owner, USceneComponent* Parent, FName Socket, FName ItemId, const FTransform& Offset)
{
	TArray<UStaticMeshComponent*> Parts;
	const FPlaceholder* Spec = FindPlaceholder(ItemId);
	const auto* Shared = GetDefault<ADroppedItem>();
	if (!Owner || !Parent || !Spec || !Shared->CubeMesh || !Shared->CylinderMesh || !Shared->PlaceholderMaterial) return Parts;
	auto Part = [&](const TCHAR* Name, FVector Size, FVector Position, bool bCylinder = false, TOptional<FLinearColor> Color = {})
	{
		auto* Mesh = NewObject<UStaticMeshComponent>(Owner, MakeUniqueObjectName(Owner, UStaticMeshComponent::StaticClass(), Name));
		Owner->AddInstanceComponent(Mesh);
		Mesh->SetupAttachment(Parent, Socket);
		Mesh->SetStaticMesh(bCylinder ? Shared->CylinderMesh : Shared->CubeMesh);
		auto* Material = UMaterialInstanceDynamic::Create(Shared->PlaceholderMaterial, Mesh);
		Material->SetVectorParameterValue(TEXT("Color"), Color.Get(Spec->Color));
		Mesh->SetMaterial(0, Material);
		Mesh->SetRelativeTransform(FTransform(FQuat::Identity, Position, Size / 100.0) * Offset);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
		Parts.Add(Mesh);
	};
	const FName Id = Spec->Id;
	if (Id == TEXT("Knife"))
	{
		Part(TEXT("Blade"), FVector(17, 4, 1), FVector(4.5, 0, 0));
		Part(TEXT("Handle"), FVector(9, 3, 2), FVector(-8.5, 0, 0));
	}
	else if (Id == TEXT("Pistol"))
	{
		Part(TEXT("Slide"), FVector(22, 4, 4), FVector(0, 0, 5));
		Part(TEXT("Grip"), FVector(6, 4, 10), FVector(-8, 0, -2));
	}
	else if (Id == TEXT("Jacket"))
	{
		Part(TEXT("Torso"), FVector(26, 35, 5), FVector::ZeroVector);
		Part(TEXT("Sleeves"), FVector(46, 10, 5), FVector(0, -12.5, 0));
	}
	else if (Id == TEXT("SmallBackpack"))
	{
		Part(TEXT("Pack"), FVector(30, 16, 40), FVector(0, -2, 0));
		Part(TEXT("FrontPocket"), FVector(22, 4, 18), FVector(0, 8, -8));
	}
	else if (Id == TEXT("WaterBottle"))
	{
		Part(TEXT("Bottle"), FVector(7, 7, 18), FVector(0, 0, -2), true);
		Part(TEXT("Cap"), FVector(3, 3, 4), FVector(0, 0, 9), true);
	}
	else if (Id == TEXT("Flashlight"))
	{
		const FLinearColor Metal(.02f, .022f, .025f);
		Part(TEXT("Handle"), FVector(3.6, 3.6, 15), FVector(0, 0, -2.5), true, Metal);
		Part(TEXT("Ring"), FVector(4.4, 4.4, 1.2), FVector(0, 0, 4.4), true);
		Part(TEXT("Head"), FVector(6, 6, 4.6), FVector(0, 0, 7.3), true, Metal);
		Part(TEXT("Lens"), FVector(5, 5, .4), FVector(0, 0, 9.8), true, FLinearColor(.75f, .72f, .6f));
	}
	else if (Id == TEXT("Bandage"))
	{
		Part(TEXT("Roll"), FVector(8, 8, 4), FVector(-2, 0, 0), true);
		Part(TEXT("Core"), FVector(2.4, 2.4, 4.05), FVector(-2, 0, 0), true, FLinearColor(.25f, .2f, .14f));
		Part(TEXT("Tail"), FVector(5, .5, 3.8), FVector(.5, 3.7, 0));
	}
	else Part(TEXT("Placeholder"), Spec->Size, FVector::ZeroVector, Spec->bCylinder);
	for (UStaticMeshComponent* Mesh : Parts) Mesh->RegisterComponent();
	return Parts;
}

bool ADroppedItem::HasWorldRepresentation(const FItemInstance& Value)
{
	return Value.IsValid() && FindPlaceholder(Value.Definition->ItemId) != nullptr;
}

bool ADroppedItem::GetWorldHalfExtent(const UItemDefinition* Definition, FVector& OutExtent)
{
	const FPlaceholder* Spec = Definition ? FindPlaceholder(Definition->ItemId) : nullptr;
	OutExtent = Spec ? Spec->RestingSize() * .5 : FVector::ZeroVector;
	return Spec != nullptr;
}

ADroppedItem* ADroppedItem::SpawnWorldItem(UWorld* World, const FInventoryItemProfile& Profile, const FTransform& Transform)
{
	if (!World || Profile.Id.IsNone() || !Profile.Definition || !Profile.Definition->IsValidDefinition()) return nullptr;
	return RestoreWorldItem(World, FItemInstance::Create(Profile.Definition), Profile.Id, Transform);
}

ADroppedItem* ADroppedItem::RestoreWorldItem(UWorld* World, const FItemInstance& NewItem, FName ProfileId, const FTransform& Transform)
{
	if (!World || ProfileId.IsNone() || !NewItem.IsValid()) return nullptr;
	if (!HasWorldRepresentation(NewItem)) return nullptr;
	auto* Dropped = World->SpawnActorDeferred<ADroppedItem>(StaticClass(), Transform,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Dropped) return nullptr;
	if (!Dropped->Initialize(NewItem, ProfileId)) { Dropped->Destroy(); return nullptr; }
	Dropped->FinishSpawning(Transform);
	if (!IsValid(Dropped)) return nullptr;
	Dropped->Body->SetMassOverrideInKg(NAME_None, FMath::Max(.01f, NewItem.Definition->MassKg));
	Dropped->Body->SetSimulatePhysics(true);
	if (!Dropped->Body->IsSimulatingPhysics()) { Dropped->Destroy(); return nullptr; }
	return Dropped;
}

bool ADroppedItem::WouldMoveAtFeet(APawn* Player) const
{
	const FPlaceholder* Spec = Item.IsValid() ? FindPlaceholder(Item.Definition->ItemId) : nullptr;
	return CanInteract(Player) && Spec && Body->IsSimulatingPhysics()
		&& !GetActorTransform().Equals(DropTransform(Player, *Spec), .1f);
}

ADroppedItem* ADroppedItem::DropFromInventory(UInventoryComponent* Inventory, FGuid InstanceId, APawn* Player, FString& Error)
{
	Error.Empty();
	FInventoryEntry Entry;
	if (!IsValid(Inventory) || !IsValid(Player) || !Player->GetWorld()
		|| !Inventory->GetItem(InstanceId, Entry) || !Entry.Item.IsValid())
	{
		Error = TEXT("Cannot drop this item right now.");
		return nullptr;
	}
	auto* Use = Player->FindComponentByClass<UPlayerItemUseComponent>();
	const bool bHeldByPlayer = Use && Use->Inventory == Inventory && Use->GetHeldId() == InstanceId;
	if (Inventory->IsReserved(InstanceId) && !bHeldByPlayer)
	{
		Error = TEXT("Stow this item before dropping it.");
		return nullptr;
	}
	const FPlaceholder* Spec = FindPlaceholder(Entry.Item.Definition->ItemId);
	if (!Spec)
	{
		Error = TEXT("This test shape stays in the inventory.");
		return nullptr;
	}
	const FTransform Transform = DropTransform(Player, *Spec);
	auto* Dropped = Player->GetWorld()->SpawnActorDeferred<ADroppedItem>(StaticClass(), Transform,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Dropped || !Dropped->Initialize(Entry.Item, Entry.ProfileId))
	{
		if (Dropped) Dropped->Destroy();
		Error = TEXT("Could not create the world item. It remains in the inventory.");
		return nullptr;
	}
	Dropped->bTransferring = true;
	Dropped->FinishSpawning(Transform);
	if (!IsValid(Dropped))
	{
		Error = TEXT("Could not create the world item. It remains in the inventory.");
		return nullptr;
	}
	Dropped->Body->SetMassOverrideInKg(NAME_None, FMath::Max(0.01, Entry.Item.Definition->MassKg * Entry.Item.Quantity));
	Dropped->Body->SetSimulatePhysics(true);
	FItemInstance Removed;
	if (!IsValid(Dropped) || !Dropped->Body->IsSimulatingPhysics()
		|| Inventory->RemoveItem(InstanceId, Removed, bHeldByPlayer) != EInventoryResult::Success)
	{
		if (IsValid(Dropped)) Dropped->Destroy();
		Error = TEXT("Could not transfer the item. It remains in the inventory.");
		return nullptr;
	}
	Dropped->Item = Removed;
	if (bHeldByPlayer) Use->ClearHeld();
	Dropped->bTransferring = false;
	return Dropped;
}

bool ADroppedItem::CanInteract(const AActor* InteractingActor) const
{
	return CanInteract(Cast<APawn>(InteractingActor));
}

FText ADroppedItem::GetInteractionPrompt(const AActor* InteractingActor) const
{
	return Item.IsValid()
		? FText::Format(NSLOCTEXT("Interaction", "Pickup", "Pick up {0}"), Item.Definition->DisplayName)
		: FText::GetEmpty();
}

void ADroppedItem::Interact(AActor* InteractingActor)
{
	if (auto* Use = InteractingActor ? InteractingActor->FindComponentByClass<UPlayerItemUseComponent>() : nullptr)
		Use->PickUpToHands(this, true);
}

bool ADroppedItem::CanInteract(const APawn* Player) const
{
	if (!IsValid(this) || IsActorBeingDestroyed() || bTransferring || !Item.IsValid()
		|| !IsValid(Player) || Player->GetWorld() != GetWorld() || !FMath::IsFinite(PickupRadius) || PickupRadius <= 0) return false;
	const FVector Feet = Player->GetActorLocation() - FVector(0, 0, Player->GetSimpleCollisionHalfHeight());
	return FVector::DistSquared(Feet, GetActorLocation()) <= FMath::Square(PickupRadius);
}

TArray<TWeakObjectPtr<ADroppedItem>> ADroppedItem::FindNearby(APawn* Player)
{
	TArray<TWeakObjectPtr<ADroppedItem>> Items;
	if (!IsValid(Player) || !Player->GetWorld()) return Items;
	for (TActorIterator<ADroppedItem> It(Player->GetWorld()); It; ++It)
		if (It->CanInteract(Player)) Items.Add(*It);
	// Stable rows while physics moves items. Duplicate names remain separate instances.
	Items.Sort([](const auto& A, const auto& B)
	{
		const FString NameA = A->GetItem().Definition->DisplayName.ToString();
		const FString NameB = B->GetItem().Definition->DisplayName.ToString();
		return NameA == NameB ? A->GetItem().InstanceId.ToString() < B->GetItem().InstanceId.ToString() : NameA < NameB;
	});
	return Items;
}

EInventoryResult ADroppedItem::PickUp(UInventoryComponent* Inventory, APawn* Player, FName Pocket, FVector2D Position, double Angle)
{
	const auto Result = StagePickUp(Inventory, Player, Pocket, Position, Angle);
	if (Result == EInventoryResult::Success) FinishStagedPickUp();
	return Result;
}

EInventoryResult ADroppedItem::StagePickUp(UInventoryComponent* Inventory, APawn* Player, FName Pocket, FVector2D Position, double Angle)
{
	if (!IsValid(Inventory) || !CanInteract(Player)) return EInventoryResult::InvalidItem;
	bTransferring = true; // AddItem broadcasts synchronously; callbacks cannot claim the actor again.
	const auto Result = Inventory->AddItem(Item, InventoryProfileId, Pocket, Position, Angle);
	if (Result != EInventoryResult::Success) { bTransferring = false; return Result; }
	bStagedPickUp = true;
	return Result;
}

void ADroppedItem::FinishStagedPickUp()
{
	if (!bStagedPickUp) return;
	bStagedPickUp = false;
	Item = FItemInstance();
	SetActorEnableCollision(false);
	SetActorHiddenInGame(true);
	OnPickedUp.Broadcast(this);
	Destroy();
}

void ADroppedItem::CancelStagedPickUp(UInventoryComponent* Inventory)
{
	if (!bStagedPickUp || !IsValid(Inventory)) return;
	FItemInstance Removed;
	Inventory->RemoveItem(Item.InstanceId, Removed, true);
	bStagedPickUp = bTransferring = false;
}

bool ADroppedItem::DropAtFeet(APawn* Player, FString& Error)
{
	Error.Empty();
	if (!CanInteract(Player)) { Error = TEXT("Floor item is no longer nearby."); return false; }
	const FPlaceholder* Spec = FindPlaceholder(Item.Definition->ItemId);
	if (!Spec || !Body->IsSimulatingPhysics()) { Error = TEXT("Cannot move this floor item."); return false; }
	TGuardValue<bool> TransferGuard(bTransferring, true);
	const FTransform Transform = DropTransform(Player, *Spec);
	if (!SetActorLocationAndRotation(Transform.GetLocation(), Transform.Rotator(), false, nullptr, ETeleportType::TeleportPhysics))
	{
		Error = TEXT("Could not move the floor item. It remains in place.");
		return false;
	}
	Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	Body->WakeAllRigidBodies();
	return true;
}

void ADroppedItem::Throw(APawn* Thrower, const FVector& Start, const FVector& Velocity)
{
	ThrownBy = Thrower;
	Body->SetNotifyRigidBodyCollision(true);
	Body->OnComponentHit.AddUniqueDynamic(this, &ADroppedItem::Landed);
	SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
	Body->SetPhysicsLinearVelocity(Velocity);
	Body->SetPhysicsAngularVelocityInDegrees(GetActorRightVector() * 540.f);
}

void ADroppedItem::Landed(UPrimitiveComponent*, AActor*, UPrimitiveComponent*, FVector, const FHitResult& Hit)
{
	APawn* Thrower = ThrownBy.Get();
	ThrownBy.Reset();
	Body->SetNotifyRigidBodyCollision(false);
	Body->OnComponentHit.RemoveDynamic(this, &ADroppedItem::Landed);
	if (!Thrower) return;
	if (ImpactSound) UGameplayStatics::PlaySoundAtLocation(this, ImpactSound, GetActorLocation());
	// Zombies only follow sounds the player caused, so the thrower is the source and this spot is the place.
	const auto* Player = Cast<Aprototype3Character>(Thrower);
	if (!Player || !Player->IsDebugInvisibleToZombies())
		UAISense_Hearing::ReportNoiseEvent(this, GetActorLocation(), ThrownImpactLoudness, Thrower, 0, TEXT("ThrownItem"));
}

void ADroppedItem::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetActorLocation().Z < CleanupZ)
	{
		Destroy();
		return;
	}
	// Keep temporary names readable even after a placeholder tumbles.
	if (const APlayerController* Controller = GetWorld()->GetFirstPlayerController())
		if (const APlayerCameraManager* Camera = Controller->PlayerCameraManager)
			Label->SetWorldRotation((Camera->GetCameraLocation() - Label->GetComponentLocation()).Rotation());
}
