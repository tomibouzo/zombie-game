#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PlayerWeaponComponent.generated.h"

class Aprototype3Character;
class UAnimInstance;
class UAnimMontage;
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
struct FInventoryEntry;

enum class EHeldWeapon : uint8 { None, Knife, Gun };

/**
 * Presents the item in the player's hands, weapon or not, and runs the guns: fire, aim and reload.
 * The item in the hands stays owned by the inventory, which also stores its magazine and loaded rounds.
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

	/** One shot. False without a loaded round, while reloading or sprinting, or before the next shot is ready. */
	bool TryFire();
	/** The fire button. An automatic gun keeps firing while it is held; a shotgun stops loading shells to fire. */
	void SetTrigger(bool bPressed);
	void SetAiming(bool bNewAiming);
	/** True only while a gun is really being aimed; reloading lowers it. */
	bool IsAiming() const;
	/** Uses the fullest magazine, or one loose round, from the pockets. Never from the backpack. */
	bool StartReload();
	bool IsReloading() const { return ReloadRemaining > 0; }
	/** Half angle of the cone in which the next shot lands, in degrees. */
	float GetSpread() const;
	/** Stops aiming and an unfinished reload, which changes nothing. */
	void CancelActions();
	int32 GetLoadedRounds() const;
	/** Zero when the gun has no magazine in it. */
	int32 GetMagazineSize() const;

	void PlayKnifeSlash(float Seconds);
	void Advance(float Seconds);

	/** The guns' numbers live in their item definitions. They all share this placeholder sound, at different pitches. */
	UPROPERTY(EditAnywhere, Category="Guns") TObjectPtr<USoundBase> FireSound;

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
	UPROPERTY(Transient) TSubclassOf<UAnimInstance> LongGunBodyClass;
	UPROPERTY() TObjectPtr<USkeletalMesh> PistolMesh;
	UPROPERTY() TObjectPtr<UAnimSequence> FireClip;
	UPROPERTY() TObjectPtr<UAnimSequence> DryFireClip;
	UPROPERTY() TObjectPtr<UAnimSequence> ReloadClip;
	UPROPERTY() TObjectPtr<UAnimSequence> PistolDrawClip;
	UPROPERTY() TObjectPtr<UAnimSequence> KnifeDrawClip;
	UPROPERTY() TObjectPtr<UAnimSequence> SlashClip;
	UPROPERTY() TObjectPtr<UAnimSequence> KnifeReadyClip;
	/** The arm clips of the gun in hands. The pistol keeps its own set above. */
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> GunHoldClip;
	/** The gun lowered across the body. Every other gun pose points ahead. */
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> GunSprintClip;
	UPROPERTY() TObjectPtr<UAnimSequence> PistolSprintClip;
	/** The resting pose now playing in the arms. */
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> ReadyClip;
	UPROPERTY(Transient) TObjectPtr<UAnimMontage> ReadyMontage;
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> GunDrawClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> GunFireClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> GunReloadClip;
	UPROPERTY(Transient) TObjectPtr<const UItemDefinition> HeldDefinition;
	EHeldWeapon Weapon = EHeldWeapon::None;
	FGuid WeaponItem;
	FGuid ReloadSource;
	bool bTrigger = false;
	FVector EyeOffset = FVector::ZeroVector;
	float AimSeconds = .18f, AimZoom = 20.f;
	float PumpTime = -1;
	bool bWantsAim = false;
	float AimAlpha = 0;
	/** Widening of the shot cone by movement and by recent shots, in degrees. */
	float MoveSpread = 0, ShotSpread = 0;
	float SinceShot = 100;
	/** Keep the sights on the centre of the view: where the eye goes, and a small turn of the gun in the hand. */
	FVector SightEye = FVector::ZeroVector;
	FQuat SightTurn = FQuat::Identity;
	/** Where each part of a long gun sits in its socket before that turn. */
	TArray<FTransform> PartPlaces;
	float BaseViewModelFOV = 0;
	float ReadyIn = 0;
	float ReloadRemaining = 0;
	float FlashRemaining = 0;
	/** Hides the small head movement caused by changing animation sets, in world space. */
	FVector EyeCorrection = FVector::ZeroVector;
	FVector EyeBeforeSwap = FVector::ZeroVector;
	bool bMeasureEyeSwap = false;

	/** The model parts of anything held except the pistol and the knife, in the hand of the view and of the body. */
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
	void ShowGun();
	bool GetGun(FInventoryEntry& Entry) const;
	void StopReload();
	void UpdateGunParts();
	void Kick(float Pitch);
	void UpdateItemUse();
	void PointLight();
	void UseAnimations(TSubclassOf<UAnimInstance> View, TSubclassOf<UAnimInstance> Body);
	void KeepReady();
	void UpdateArmPitch();
	float PlayArms(UAnimSequence* Clip, float Seconds, float BlendIn, float BlendOut);
	void FinishReload();
	void SetMagazineVisible(bool bVisible);
	void UpdateSights(float Seconds);
	void UpdateSpread(float Seconds);
	void UpdateCamera(float Seconds);
	FTransform ViewTransform() const;
};
