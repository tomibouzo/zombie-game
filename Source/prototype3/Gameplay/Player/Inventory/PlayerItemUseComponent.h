#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Gameplay/Items/ItemInstance.h"
#include "Gameplay/Player/Inventory/InventoryTypes.h"
#include "PlayerItemUseComponent.generated.h"

class UInventoryComponent;
class UPlayerVitalsComponent;
class AInventoryTestSpikes;
class UHealingItemActionData;
class UItemActionData;
class ADroppedItem;
class USpotLightComponent;

enum class EBackpackMode : uint8 { Closed, Selecting, Quick, Slow };
/** Merge pours a sack, stored or on the floor, into another sack of the same rounds. */
enum class EInventoryArrangement : uint8 { Move, PickUp, Drop, FloorDrop, Take, Stow, TakeFloor, Merge };
/** What right-clicking an item in the inventory offers. */
enum class EItemMenuAction : uint8 { None, ReloadMagazine, OpenBox, RemoveMagazine };

/** A proposed operation only. Ownership stays at the source until commit. */
struct FInventoryArrangement
{
	EInventoryArrangement Kind = EInventoryArrangement::Move;
	FGuid ItemId;
	/** The sack that receives a merge. */
	FGuid TargetId;
	TWeakObjectPtr<ADroppedItem> FloorItem;
	FName Pocket;
	FVector2D Position = FVector2D::ZeroVector;
	double Angle = 0;
};

/** First playable item slice. Hands reference a reserved owned instance, never a copy. */
UCLASS(ClassGroup=(Player), meta=(BlueprintSpawnableComponent))
class PROTOTYPE3_API UPlayerItemUseComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UPlayerItemUseComponent();
	static constexpr int32 QuickPocketCount = 3;
	static FName QuickPocketId(int32 Index);
	static bool IsQuickPocket(FName Pocket);
	UPROPERTY(EditAnywhere, Category="Prototype") bool bEnablePrototype = true;
	UPROPERTY(EditAnywhere, Category="Prototype") bool bSpawnTestSpikes = true;
	UPROPERTY(EditAnywhere, Category="Prototype", meta=(ClampMin="0.01")) float QuickBackpackOpenSeconds = .5f;
	UPROPERTY(EditAnywhere, Category="Prototype", meta=(ClampMin="0.01")) float SlowBackpackOpenSeconds = 2.5f;
	UPROPERTY(EditAnywhere, Category="Prototype", meta=(ClampMin="0.01")) float ArrangementSeconds = .3f;
	UPROPERTY(EditAnywhere, Category="Prototype", meta=(ClampMin="0", Units="cm/s")) float ThrowSpeed = 1100.f;
	UPROPERTY(EditAnywhere, Category="Prototype", meta=(ClampMin="0.01")) double QuickMaxItemMassKg = 0.6;
	UPROPERTY(EditAnywhere, Category="Prototype") FVector2D QuickSize = FVector2D(220,220);
	UPROPERTY(EditAnywhere, Category="Prototype") FVector2D BackpackSize = FVector2D(420,600);
	UPROPERTY(EditAnywhere, Category="Prototype", meta=(ClampMin="0.1", ClampMax="1")) float QuickUseHoldSeconds = 0.3f;
	/** Beam of a held light source. Provisional values. */
	UPROPERTY(EditAnywhere, Category="Prototype|Light", meta=(ClampMin="0")) float HeldLightIntensity = 12000.f;
	UPROPERTY(EditAnywhere, Category="Prototype|Light", meta=(ClampMin="1", ClampMax="80", Units="deg")) float HeldLightOuterCone = 28.f;
	UPROPERTY(EditAnywhere, Category="Prototype|Light", meta=(ClampMin="100", Units="cm")) float HeldLightRange = 2200.f;
	UPROPERTY(Transient) TObjectPtr<UInventoryComponent> Inventory;
	UPROPERTY(Transient) FItemInstance Backpack;
	static FName HandsPocketId() { return TEXT("Hands"); }
	bool EquipToHands(FGuid Id);
	bool PickUpToHands(ADroppedItem* Floor, bool bRequireLook = false);
	static constexpr float FloorPickupTraceDistance = 300.f;
	ADroppedItem* GetLookedAtFloorItem(float* OutHitDistance = nullptr) const;
	bool DropHeld();
	/** Throws the held item where the player looks. It stays an ordinary floor item afterwards. */
	bool ThrowHeld();
	bool Stow();
	void ClearHeld();
	static EItemMenuAction GetMenuAction(const FItemInstance& Item);
	static FString GetMenuLabel(EItemMenuAction Action);
	/** Runs the item's menu action, if the player can reach it. Status says what happened either way. */
	bool RunMenuAction(FGuid Id);
	/** Fills a magazine from the sacks within reach: pockets, hands, and the backpack or chest while open. */
	bool FillMagazine(FGuid Id);
	bool OpenAmmoBox(FGuid Id);
	/** Takes the magazine out of a gun, into a pocket if it fits, otherwise next to the gun. */
	bool RemoveMagazine(FGuid Id);
	/** What the gun can be reloaded with right now: the fullest magazine, or a sack, in a pocket. Never the backpack. */
	FGuid FindPocketAmmo(const FItemInstance& Gun) const;
	bool HasStowHome() const;
	bool CanReplaceWithFloorItem() const;
	bool IsPickupBlockedNoticeVisible() const;
	bool HandlePrimaryAction();
	bool PressItemAction(bool bSecondary);
	void ReleaseItemAction(bool bSecondary);
	void CancelUse();
	void PressQuickItem(int32 Slot);
	void ReleaseQuickItem(int32 Slot);
	void CancelQuickItemHold();
	/** True when the held item declares the ToggleLight action in either slot. */
	bool IsHeldLightSource() const;
	/** Switches the held light source. False, with nothing changed, when no light source is held. */
	bool ToggleHeldLight();
	/** The light belongs to the item in the hands: it is off whenever that item is not held. */
	bool IsHeldLightOn() const { return bHeldLightOn && HeldId.IsValid() && HeldId == HeldLightItem; }
	/** Places the beam at the lens of the held light. */
	void PointHeldLight(const FVector& Origin, const FVector& Target);
	bool BeginOpenBackpack(bool bSelectMode = false);
	void ReleaseBackpackInput();
	void CloseBackpack();
	bool OpenChest(FName PocketId);
	FName GetOpenChest() const { return OpenChestPocket; }
	EBackpackMode GetBackpackMode() const { return BackpackMode; }
	bool IsBackpackActive() const { return bOpening || bBackpackOpen; }
	bool IsArranging() const { return bArranging; }
	bool RequestArrangement(const FInventoryArrangement& Request);
	void CancelArrangement();
	const FInventoryArrangement& GetArrangement() const { return Arrangement; }
	const FInventoryEntry& GetArrangementSource() const { return ArrangementSource; }
	float GetArrangementProgress() const;
	void ToggleBackpackEquipment();
	bool CanAccess(FName Pocket) const;
	bool IsUsing() const { return bUsing; }
	bool IsOpeningBackpack() const { return bOpening; }
	bool IsBackpackOpen() const { return bBackpackOpen; }
	bool IsBackpackEquipped() const { return bBackpackEquipped; }
	bool HasHeldItem() const { return HeldId.IsValid(); }
	FGuid GetHeldId() const { return HeldId; }
	float GetProgress() const;
	/** Length of the use in progress. */
	float GetUseSeconds() const { return Duration; }
	FString GetHeldName() const;
	FString Status;
	/** A short message for the player during gameplay; empty once it has expired. */
	FString GetNotice() const;
	void ShowNotice(const FString& Text);
	/** Fixture/setup helper. Player storage placement is always manual through the panel. */
	bool Transfer(FGuid Id, FName Pocket);
	void Advance(float Seconds);
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction* Tick) override;
private:
	friend class UZoneTravelComponent;
	FName OpenChestPocket;
	UPROPERTY(Transient) TObjectPtr<UPlayerVitalsComponent> Vitals;
	UPROPERTY(Transient) TObjectPtr<USpotLightComponent> HeldLight;
	bool bHeldLightOn = false;
	FGuid HeldLightItem;
	UPROPERTY(Transient) TObjectPtr<AInventoryTestSpikes> Spikes;
	FGuid HeldId;
	float PickupBlockedUntil = 0;
	FString Notice;
	double NoticeUntil = 0;
	bool bUsing = false, bOpening = false, bBackpackOpen = false, bBackpackEquipped = true;
	float Elapsed = 0, Duration = 3;
	EBackpackMode BackpackMode = EBackpackMode::Closed;
	float BackpackInputElapsed = 0;
	double BackpackInputStartTime = 0;
	bool bRestoreBackpackStance = false, bPreviouslyCrouched = false;
	bool bArranging = false;
	float ArrangementElapsed = 0;
	FInventoryArrangement Arrangement;
	UPROPERTY(Transient) FInventoryEntry ArrangementSource;
	FGuid ArrangementHeldId;
	bool ValidateArrangement(const FInventoryArrangement& Request, FInventoryEntry& Source) const;
	bool CommitArrangement(const FInventoryArrangement& Request);
	void SelectQuickBackpack();
	float BackpackHoldThreshold() const;
	void StopInventoryMovement();
	int32 HeldQuickItem = INDEX_NONE;
	float QuickHoldElapsed = 0;
	bool bQuickUseAttempted = false;
	bool bUsingFromQuickKey = false;
	bool bActiveSecondary = false;
	const UHealingItemActionData* HealingAction(bool bSecondary) const;
	bool HandleWeaponAction(const UItemActionData* Contract);
	bool IsWithinReach(const FInventoryEntry& Entry) const;
	void UpdateVisual();
	void TrySpawnSpikes();
	bool bSpikesSpawnAttempted = false;
	UFUNCTION() void HealthChanged(float Current, float Maximum, float Percentage);
	UFUNCTION() void DamageApplied(float Amount, bool bInterruptActions);
};
