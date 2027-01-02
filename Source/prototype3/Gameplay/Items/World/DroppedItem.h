#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Gameplay/Items/ItemInstance.h"
#include "Gameplay/Player/Inventory/InventoryTypes.h"
#include "Gameplay/Player/Interaction/Interactable.h"
#include "DroppedItem.generated.h"

class UBoxComponent;
class UInventoryComponent;
class UStaticMesh;
class UStaticMeshComponent;
class USceneComponent;
class UMaterialInterface;
class UTextRenderComponent;
class APawn;
class UItemDefinition;
class UPrimitiveComponent;
class USoundBase;

DECLARE_MULTICAST_DELEGATE_OneParam(FDroppedItemPickedUp, AActor*);

/** Temporary physical representation of one owned item, with guarded local transfers. */
UCLASS(Config=Game)
class PROTOTYPE3_API ADroppedItem : public AActor, public IInteractable
{
	GENERATED_BODY()
public:
	ADroppedItem();
	virtual void Tick(float DeltaSeconds) override;

	/** Spawn first; remove from the source only when the world representation is ready. */
	static ADroppedItem* DropFromInventory(UInventoryComponent* Inventory, FGuid InstanceId, APawn* Player, FString& Error);
	static bool HasWorldRepresentation(const FItemInstance& Item);
	/** Creates one NEW world-owned instance; never copies an existing inventory identity. */
	static ADroppedItem* SpawnWorldItem(UWorld* World, const FInventoryItemProfile& Profile, const FTransform& Transform, int32 Quantity = 1);
	static ADroppedItem* RestoreWorldItem(UWorld* World, const FItemInstance& Item, FName ProfileId, const FTransform& Transform);
	/** Builds the item's simple model. The floor item and the player's hand show the same one. */
	static TArray<UStaticMeshComponent*> AddModel(AActor* Owner, USceneComponent* Parent, FName Socket, FName ItemId, const FTransform& Offset);
	/** Where the shotgun's pump rests in its model. */
	static FVector PumpRest() { return FVector(6, 0, 2.2); }
	/** The part of a model with this name, or null. */
	static UStaticMeshComponent* FindPart(const TArray<UStaticMeshComponent*>& Parts, const TCHAR* Name);
	static bool GetWorldHalfExtent(const UItemDefinition* Definition, FVector& OutExtent);
	bool WouldMoveAtFeet(APawn* Player) const;
	static TArray<TWeakObjectPtr<ADroppedItem>> FindNearby(APawn* Player);
	bool CanInteract(const APawn* Player) const;
	virtual bool CanInteract(const AActor* InteractingActor) const override;
	virtual FText GetInteractionPrompt(const AActor* InteractingActor) const override;
	virtual void Interact(AActor* InteractingActor) override;
	EInventoryResult PickUp(UInventoryComponent* Inventory, APawn* Player, FName Pocket, FVector2D Position, double Angle);
	/** Reserve a floor transfer while another ownership change commits. */
	EInventoryResult StagePickUp(UInventoryComponent* Inventory, APawn* Player, FName Pocket, FVector2D Position, double Angle);
	void FinishStagedPickUp();
	FDroppedItemPickedUp OnPickedUp;
	/** Moves loose rounds into a sack the player owns. What does not fit stays here; an empty pile is gone. */
	int32 GiveRounds(UInventoryComponent* Inventory, FGuid Sack);
	void CancelStagedPickUp(UInventoryComponent* Inventory);
	bool DropAtFeet(APawn* Player, FString& Error);
	/** Sends this item flying from Start. Its first impact makes a noise that zombies investigate. */
	void Throw(APawn* Thrower, const FVector& Start, const FVector& Velocity);
	const FItemInstance& GetItem() const { return Item; }
	FName GetInventoryProfileId() const { return InventoryProfileId; }
	UBoxComponent* GetBody() const { return Body; }
	float GetCleanupZ() const { return CleanupZ; }
	float GetPickupRadius() const { return PickupRadius; }

protected:
	/** Nearby floor interaction distance in centimetres, measured from the player's feet. */
	UPROPERTY(Config, EditDefaultsOnly, Category="Item|World", meta=(ClampMin="1"))
	float PickupRadius = 250.f;
	/** World-space lower boundary in cm. Lower this for levels with playable areas below -100 m. */
	UPROPERTY(Config, EditDefaultsOnly, Category="Item|World")
	float CleanupZ = -10000.f;

private:
	friend class UZoneTravelComponent;
	UPROPERTY(VisibleAnywhere, Category="Item|World")
	TObjectPtr<UBoxComponent> Body;
	UPROPERTY(VisibleAnywhere, Category="Item|World")
	TObjectPtr<UTextRenderComponent> Label;
	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> PlaceholderMaterial;
	UPROPERTY(VisibleInstanceOnly, Category="Item")
	FItemInstance Item;
	UPROPERTY(VisibleInstanceOnly, Category="Item")
	FName InventoryProfileId;
	bool bTransferring = false;
	bool bStagedPickUp = false;
	/** Set from the throw until the first impact. */
	TWeakObjectPtr<APawn> ThrownBy;
	UPROPERTY()
	TObjectPtr<USoundBase> ImpactSound;
	UFUNCTION()
	void Landed(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector Impulse, const FHitResult& Hit);
	bool Initialize(const FItemInstance& InItem, FName ProfileId);
};
