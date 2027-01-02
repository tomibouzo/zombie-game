#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PlayerWeaponComponent.generated.h"

class Aprototype3Character;
class UAnimInstance;
class UAnimSequence;
class UInventoryComponent;
class UItemDefinition;
class UPlayerItemUseComponent;
class UPointLightComponent;
class UPrimitiveComponent;
class USkeletalMesh;
class USkeletalMeshComponent;
class USoundBase;
class UStaticMeshComponent;

enum class EHeldWeapon : uint8 { None, Knife, Pistol };

/**
 * Presents the item in the player's hands, weapon or not, and runs the pistol: fire, aim and reload.
 * The item in the hands stays owned by the inventory, which also stores its loaded rounds.
 * Knife damage belongs to UPlayerMeleeComponent, next to the unarmed punch.
 */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class PROTOTYPE3_API UPlayerWeaponComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPlayerWeaponComponent();

	/** The weapon a definition represents, decided by the actions it declares. */
	static EHeldWeapon WeaponType(const UItemDefinition* Definition);

	/** Matches models and animations to the held item. Safe to call every frame. */
	void RefreshHeldItem();
	EHeldWeapon GetWeapon() const { return Weapon; }

	/** One shot. False without a loaded round, while reloading, or before the next shot is ready. */
	bool TryFire();
	void SetAiming(bool bNewAiming);
	/** True only while the pistol is really being aimed; reloading lowers it. */
	bool IsAiming() const;
	bool StartReload();
	bool IsReloading() const { return ReloadRemaining > 0; }
	/** Stops aiming and an unfinished reload, which adds no rounds. */
	void CancelActions();
	int32 GetLoadedRounds() const;
	int32 GetMagazineSize() const { return FMath::Max(MagazineSize, 1); }

	void PlayKnifeSlash(float Seconds);
	void Advance(float Seconds);

	/** Two body shots kill a standard zombie (60 health). Provisional values. */
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="0")) float PistolDamage = 30.f;
	/** Compared with the zombie's interrupt threshold (25): every hit staggers it. */
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="0")) float PistolImpact = 30.f;
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="1")) int32 MagazineSize = 10;
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="0.05", Units="s")) float FireInterval = .3f;
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="0.1", Units="s")) float ReloadSeconds = 2.f;
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="100", Units="cm")) float PistolRange = 6000.f;
	/** Half angle of the shot cone. */
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="0", Units="deg")) float HipSpread = 2.f;
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="0", Units="deg")) float MovingSpread = 1.5f;
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="0", Units="deg")) float AimSpread = .25f;
	UPROPERTY(EditAnywhere, Category="Pistol", meta=(ClampMin="0", Units="deg")) float RecoilPitch = .9f;
	UPROPERTY(EditAnywhere, Category="Pistol|Aim", meta=(ClampMin="0.01", Units="s")) float AimSeconds = .18f;
	/** Degrees removed from the view while aiming. */
	UPROPERTY(EditAnywhere, Category="Pistol|Aim", meta=(ClampMin="0", ClampMax="60", Units="deg")) float AimZoom = 20.f;
	/** Moves the eye behind the sights, in camera space (forward, right, up). */
	UPROPERTY(EditAnywhere, Category="Pistol|Aim") FVector AimEyeOffset = FVector(0, 10.95, 1.8);
	UPROPERTY(EditAnywhere, Category="Pistol") TObjectPtr<USoundBase> FireSound;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction* Tick) override;

private:
	friend struct FPlayerWeaponTestAccess;
	UPROPERTY(Transient) TObjectPtr<Aprototype3Character> Character;
	UPROPERTY(Transient) TObjectPtr<UPlayerItemUseComponent> Use;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> PistolView;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> PistolBody;
	UPROPERTY(Transient) TArray<TObjectPtr<UPrimitiveComponent>> KnifeParts;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> MuzzleFlash;
	UPROPERTY(Transient) TSubclassOf<UAnimInstance> UnarmedView;
	UPROPERTY(Transient) TSubclassOf<UAnimInstance> UnarmedBody;
	UPROPERTY(Transient) TSubclassOf<UAnimInstance> WeaponView;
	UPROPERTY(Transient) TSubclassOf<UAnimInstance> PistolBodyClass;
	UPROPERTY(Transient) TSubclassOf<UAnimInstance> KnifeBodyClass;
	UPROPERTY() TObjectPtr<USkeletalMesh> PistolMesh;
	UPROPERTY() TObjectPtr<UAnimSequence> FireClip;
	UPROPERTY() TObjectPtr<UAnimSequence> DryFireClip;
	UPROPERTY() TObjectPtr<UAnimSequence> ReloadClip;
	UPROPERTY() TObjectPtr<UAnimSequence> PistolDrawClip;
	UPROPERTY() TObjectPtr<UAnimSequence> KnifeDrawClip;
	UPROPERTY() TObjectPtr<UAnimSequence> SlashClip;
	UPROPERTY() TObjectPtr<UAnimSequence> KnifeReadyClip;
	EHeldWeapon Weapon = EHeldWeapon::None;
	FGuid WeaponItem;
	bool bWantsAim = false;
	float AimAlpha = 0;
	float BaseViewModelFOV = 0;
	float ReadyIn = 0;
	float ReloadRemaining = 0;
	float FlashRemaining = 0;
	/** Hides the small head movement caused by changing animation sets, in world space. */
	FVector EyeCorrection = FVector::ZeroVector;
	FVector EyeBeforeSwap = FVector::ZeroVector;
	bool bMeasureEyeSwap = false;

	/** Anything held that is not a weapon: its model parts, in the hand of the view and of the body. */
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> ItemParts;
	UPROPERTY() TObjectPtr<UAnimSequence> ItemHoldClip;
	UPROPERTY() TObjectPtr<UAnimSequence> ItemDrawClip;
	UPROPERTY() TObjectPtr<UAnimSequence> FlashlightHoldClip;
	UPROPERTY() TObjectPtr<UAnimSequence> FlashlightDrawClip;
	UPROPERTY() TObjectPtr<UAnimSequence> BandageUseClip;
	UPROPERTY() TObjectPtr<UAnimSequence> ConsumeClip;
	FName HeldItemId;
	bool bShowingUse = false;

	void CreateModels();
	void ShowItem(FName ItemId);
	void UpdateItemUse();
	void PointLight();
	void UseAnimations(TSubclassOf<UAnimInstance> View, TSubclassOf<UAnimInstance> Body);
	void KeepReady();
	void UpdateArmPitch();
	float PlayArms(UAnimSequence* Clip, float Seconds, float BlendIn, float BlendOut);
	void FinishReload();
	void SetMagazineVisible(bool bVisible);
	void UpdateCamera(float Seconds);
	FTransform ViewTransform() const;
};
