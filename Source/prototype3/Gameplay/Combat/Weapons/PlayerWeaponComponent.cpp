#include "Gameplay/Combat/Weapons/PlayerWeaponComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Characters/prototype3Character.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "Gameplay/Combat/CombatImpact.h"
#include "Gameplay/Items/ItemActionData.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Perception/AISense_Hearing.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"

namespace
{
const FName GripSocket(TEXT("HandGrip_R"));
const FName MuzzleSocket(TEXT("Muzzle"));
const FName ArmsSlot(TEXT("Arms"));
const FName MagazineBone(TEXT("Magazine"));
// TEMPORARY until the stealth rework: multiplies each zombie's hearing radius (700 cm gives about 30 m).
constexpr float ShotLoudness = 4.3f;

template <typename T> void Find(TObjectPtr<T>& Target, const TCHAR* Path)
{
	ConstructorHelpers::FObjectFinder<T> Asset(Path);
	if (Asset.Succeeded()) Target = Asset.Object;
}
}

UPlayerWeaponComponent::UPlayerWeaponComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// After the character's pose, so the camera offset uses this frame's head position.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	Find(PistolMesh, TEXT("/Game/Weapons/Pistol/Meshes/SKM_Pistol.SKM_Pistol"));
	Find(FireClip, TEXT("/Game/Characters/Mannequins/Anims/Pistol/MM_Pistol_Fire.MM_Pistol_Fire"));
	Find(DryFireClip, TEXT("/Game/Weapons/Pistol/Anims/AS_Pistol_DryFire.AS_Pistol_DryFire"));
	Find(ReloadClip, TEXT("/Game/Weapons/Pistol/Anims/AS_Pistol_Reload.AS_Pistol_Reload"));
	Find(PistolDrawClip, TEXT("/Game/Weapons/Pistol/Anims/AS_Pistol_Draw.AS_Pistol_Draw"));
	Find(KnifeDrawClip, TEXT("/Game/Weapons/Knife/Anims/AS_Knife_Draw.AS_Knife_Draw"));
	Find(KnifeReadyClip, TEXT("/Game/Weapons/Knife/Anims/AS_Knife_Ready.AS_Knife_Ready"));
	Find(SlashClip, TEXT("/Game/Weapons/Knife/Anims/AS_Knife_Slash.AS_Knife_Slash"));
	Find(FireSound, TEXT("/Game/Weapons/GrenadeLauncher/Audio/FirstPersonTemplateWeaponFire02.FirstPersonTemplateWeaponFire02"));
}

EHeldWeapon UPlayerWeaponComponent::WeaponType(const UItemDefinition* Definition)
{
	const auto* Primary = Definition ? Cast<UIntentItemActionData>(Definition->PrimaryAction) : nullptr;
	if (!Primary || !Primary->ActionTag.IsValid()) return EHeldWeapon::None;
	if (Primary->ActionTag == FGameplayTag::RequestGameplayTag(TEXT("Item.Action.MeleeAttack"), false)) return EHeldWeapon::Knife;
	if (Primary->ActionTag == FGameplayTag::RequestGameplayTag(TEXT("Item.Action.Fire"), false)) return EHeldWeapon::Pistol;
	return EHeldWeapon::None;
}

void UPlayerWeaponComponent::BeginPlay()
{
	Super::BeginPlay();
	Character = Cast<Aprototype3Character>(GetOwner());
	Use = GetOwner()->FindComponentByClass<UPlayerItemUseComponent>();
	if (!Character || !Use) { SetComponentTickEnabled(false); return; }
	// Not in the constructor: these animation classes refer back to the player Blueprint.
	WeaponView = LoadClass<UAnimInstance>(nullptr, TEXT("/Game/Weapons/Anims/ABP_FP_Weapon.ABP_FP_Weapon_C"));
	PistolBodyClass = LoadClass<UAnimInstance>(nullptr, TEXT("/Game/Variant_Shooter/Anims/ABP_TP_Pistol.ABP_TP_Pistol_C"));
	KnifeBodyClass = LoadClass<UAnimInstance>(nullptr, TEXT("/Game/Weapons/Knife/Anims/ABP_TP_Knife.ABP_TP_Knife_C"));
	UnarmedView = Character->GetFirstPersonMesh()->GetAnimClass();
	UnarmedBody = Character->GetMesh()->GetAnimClass();
	BaseViewModelFOV = Character->GetFirstPersonCameraComponent()->FirstPersonFieldOfView;
	CreateModels();
	RefreshHeldItem();
}

void UPlayerWeaponComponent::CreateModels()
{
	auto* View = Character->GetFirstPersonMesh();
	auto* Body = Character->GetMesh();
	auto Prepare = [](UPrimitiveComponent* Part, bool bView)
	{
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetOnlyOwnerSee(bView);
		Part->SetOwnerNoSee(!bView);
		Part->SetCastShadow(!bView);
		Part->FirstPersonPrimitiveType = bView ? EFirstPersonPrimitiveType::FirstPerson : EFirstPersonPrimitiveType::WorldSpaceRepresentation;
		Part->SetVisibility(false);
	};
	for (const bool bView : { true, false })
	{
		auto* Gun = NewObject<USkeletalMeshComponent>(GetOwner(), bView ? TEXT("HeldPistolView") : TEXT("HeldPistolBody"));
		Gun->SetupAttachment(bView ? View : Body, GripSocket);
		Gun->SetSkeletalMeshAsset(PistolMesh);
		Prepare(Gun, bView);
		Gun->RegisterComponent();
		(bView ? PistolView : PistolBody) = Gun;
	}
	// No knife model exists yet: a dark blade and handle, in the same proportions as the dropped knife.
	auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	// The mannequin's right hand: fingers point along -X and the thumb side is +Z.
	const FVector Along = FVector(-.85f, 0, .5f).GetSafeNormal();
	const FQuat Direction = FRotationMatrix::MakeFromXZ(Along, FVector::CrossProduct(Along, FVector::RightVector)).ToQuat();
	struct FPart { const TCHAR* Name; FVector Size; float Forward; FLinearColor Color; };
	const FPart Parts[] = {
		{ TEXT("Handle"), FVector(11, 2, 2.8f), 0, FLinearColor(.015f, .012f, .01f) },
		{ TEXT("Blade"), FVector(13, .5f, 3), 12, FLinearColor(.16f, .17f, .18f) },
		{ TEXT("Tip"), FVector(4, .5f, 1.6f), 20, FLinearColor(.16f, .17f, .18f) } };
	for (const FPart& Part : Parts)
		for (const bool bView : { true, false })
		{
			auto* Mesh = NewObject<UStaticMeshComponent>(GetOwner(), FName(FString(TEXT("HeldKnife")) + Part.Name + (bView ? TEXT("View") : TEXT("Body"))));
			Mesh->SetupAttachment(bView ? View : Body, TEXT("hand_r"));
			Mesh->SetStaticMesh(Cube);
			auto* Tint = UMaterialInstanceDynamic::Create(Material, Mesh);
			Tint->SetVectorParameterValue(TEXT("Color"), Part.Color);
			Mesh->SetMaterial(0, Tint);
			// The palm lies between the wrist and the middle finger.
			Mesh->SetRelativeLocationAndRotation(FVector(-9, 3, 0) + Along * Part.Forward, Direction);
			Mesh->SetRelativeScale3D(Part.Size / 100.f);
			Prepare(Mesh, bView);
			Mesh->RegisterComponent();
			KnifeParts.Add(Mesh);
		}
	MuzzleFlash = NewObject<UPointLightComponent>(GetOwner(), TEXT("PistolMuzzleFlash"));
	MuzzleFlash->SetupAttachment(PistolView, MuzzleSocket);
	MuzzleFlash->SetMobility(EComponentMobility::Movable);
	MuzzleFlash->SetIntensity(9000.f);
	MuzzleFlash->SetAttenuationRadius(900.f);
	MuzzleFlash->SetLightColor(FLinearColor(1.f, .72f, .4f));
	MuzzleFlash->SetVisibility(false);
	MuzzleFlash->RegisterComponent();
}

void UPlayerWeaponComponent::UseAnimations(TSubclassOf<UAnimInstance> View, TSubclassOf<UAnimInstance> Body)
{
	auto* ViewMesh = Character->GetFirstPersonMesh();
	if (!View || !Body || (ViewMesh->GetAnimClass() == View && Character->GetMesh()->GetAnimClass() == Body)) return;
	EyeBeforeSwap = ViewTransform().GetLocation() - Character->GetActorLocation();
	bMeasureEyeSwap = true;
	Character->GetMesh()->SetAnimInstanceClass(Body);
	// Hold back the first update until the variables below are set.
	const bool bOldRefPose = ViewMesh->bUseRefPoseOnInitAnim;
	ViewMesh->bUseRefPoseOnInitAnim = true;
	ViewMesh->SetAnimInstanceClass(View);
	ViewMesh->bUseRefPoseOnInitAnim = bOldRefPose;
	// The shooter template fills these only for its own character class.
	if (UAnimInstance* Anim = ViewMesh->GetAnimInstance(); Anim && View == WeaponView)
		for (const auto& Pair : { TPair<FName, UObject*>(TEXT("First Person Camera"), Character->GetFirstPersonCameraComponent()),
			TPair<FName, UObject*>(TEXT("First Person Mesh"), ViewMesh) })
		{
			auto* Property = FindFProperty<FObjectProperty>(Anim->GetClass(), Pair.Key);
			if (Property && Pair.Value->IsA(Property->PropertyClass)) Property->SetObjectPropertyValue_InContainer(Anim, Pair.Value);
			else UE_LOG(LogTemp, Error, TEXT("The weapon animation has no usable '%s' variable."), *Pair.Key.ToString());
		}
	UpdateArmPitch();
	ViewMesh->TickAnimation(0, false);
	ViewMesh->RefreshBoneTransforms();
}

void UPlayerWeaponComponent::RefreshHeldItem()
{
	if (!Character || !Use || !PistolView) return;
	FInventoryEntry Entry;
	const bool bHeld = Character->IsAlive() && Use->Inventory && Use->Inventory->GetItem(Use->GetHeldId(), Entry);
	const EHeldWeapon NewWeapon = bHeld ? WeaponType(Entry.Item.Definition) : EHeldWeapon::None;
	const FGuid NewItem = NewWeapon == EHeldWeapon::None ? FGuid() : Entry.Item.InstanceId;
	if (Weapon == NewWeapon && WeaponItem == NewItem) return;
	CancelActions();
	Weapon = NewWeapon;
	WeaponItem = NewItem;
	const bool bPistol = Weapon == EHeldWeapon::Pistol, bKnife = Weapon == EHeldWeapon::Knife;
	PistolView->SetVisibility(bPistol);
	PistolBody->SetVisibility(bPistol);
	for (auto& Part : KnifeParts) Part->SetVisibility(bKnife);
	if (!bPistol) { MuzzleFlash->SetVisibility(false); FlashRemaining = 0; }
	if (bPistol) UseAnimations(WeaponView, PistolBodyClass);
	else if (bKnife) UseAnimations(WeaponView, KnifeBodyClass);
	else UseAnimations(UnarmedView, UnarmedBody);
	// Already at the hip on the first frame, so the weapon is drawn instead of appearing.
	if (bPistol) ReadyIn = PlayArms(PistolDrawClip, .6f, 0, .1f) * .75f;
	else if (bKnife) ReadyIn = PlayArms(KnifeDrawClip, .4f, 0, .1f) * .75f;
	else ReadyIn = 0;
}

float UPlayerWeaponComponent::PlayArms(UAnimSequence* Clip, float Seconds, float BlendIn, float BlendOut)
{
	UAnimInstance* Anim = Character ? Character->GetFirstPersonMesh()->GetAnimInstance() : nullptr;
	if (!Anim || !Clip || Seconds <= 0) return 0;
	Anim->PlaySlotAnimationAsDynamicMontage(Clip, ArmsSlot, BlendIn, BlendOut, Clip->GetPlayLength() / Seconds);
	return Seconds;
}

void UPlayerWeaponComponent::UpdateArmPitch()
{
	// The arm clips were made looking straight ahead. The animation blueprint levels the arms before a clip
	// is added and pitches them back after it, so reloads and slashes look the same at every view angle.
	auto* ViewMesh = Character->GetFirstPersonMesh();
	UAnimInstance* Anim = ViewMesh->GetAnimInstance();
	if (!Anim || Anim->GetClass() != WeaponView) return;
	const FVector Look = ViewMesh->GetComponentTransform().InverseTransformVectorNoScale(Character->GetControlRotation().Vector());
	const FQuat ToView(FVector::XAxisVector, FMath::Atan2(Look.Z, FMath::Max(FMath::Abs(Look.Y), UE_KINDA_SMALL_NUMBER)));
	for (const auto& Pair : { TPair<FName, FRotator>(TEXT("LevelArms"), ToView.Inverse().Rotator()), TPair<FName, FRotator>(TEXT("ArmsToView"), ToView.Rotator()) })
		if (auto* Property = FindFProperty<FStructProperty>(Anim->GetClass(), Pair.Key); Property && Property->Struct == TBaseStructure<FRotator>::Get())
			*Property->ContainerPtrToValuePtr<FRotator>(Anim) = Pair.Value;
}

void UPlayerWeaponComponent::KeepKnifeReady()
{
	UAnimInstance* Anim = Character->GetFirstPersonMesh()->GetAnimInstance();
	// Draw and slash end in this pose, so it takes over while they blend out.
	if (Weapon == EHeldWeapon::Knife && Anim && KnifeReadyClip && !Anim->GetCurrentActiveMontage())
		Anim->PlaySlotAnimationAsDynamicMontage(KnifeReadyClip, ArmsSlot, .08f, .08f, 1.f, 100);
}

void UPlayerWeaponComponent::PlayKnifeSlash(float Seconds)
{
	if (Weapon == EHeldWeapon::Knife) PlayArms(SlashClip, Seconds, .03f, .08f);
}

FTransform UPlayerWeaponComponent::ViewTransform() const
{
	// Matches what the player sees, including the eye offset while aiming.
	const auto* Camera = Character->GetFirstPersonCameraComponent();
	FTransform Offset;
	float Zoom;
	Camera->GetAdditiveOffset(Offset, Zoom);
	return Offset * FTransform(Character->GetController() ? Character->GetControlRotation().Quaternion() : Camera->GetComponentQuat(),
		Camera->GetComponentLocation());
}

int32 UPlayerWeaponComponent::GetLoadedRounds() const
{
	FInventoryEntry Entry;
	if (Weapon != EHeldWeapon::Pistol || !Use || !Use->Inventory || !Use->Inventory->GetItem(WeaponItem, Entry)) return 0;
	return Entry.Item.GetLoadedRounds(GetMagazineSize());
}

bool UPlayerWeaponComponent::TryFire()
{
	RefreshHeldItem();
	UWorld* World = GetWorld();
	if (!World || Weapon != EHeldWeapon::Pistol || !Character->IsAlive() || Use->IsBackpackActive() || ReadyIn > 0 || IsReloading()) return false;
	const int32 Rounds = GetLoadedRounds();
	ReadyIn = FMath::Max(FireInterval, .05f);
	if (Rounds <= 0)
	{
		PlayArms(DryFireClip, .4f, .03f, .1f);
		Use->Status = TEXT("The pistol is empty.");
		return false;
	}
	// Spend the round first: damage listeners may react to the shot.
	if (!Use->Inventory->SetLoadedRounds(WeaponItem, Rounds - 1)) return false;

	const FTransform View = ViewTransform();
	const float Spread = FMath::Lerp(HipSpread + (Character->GetVelocity().SizeSquared2D() > 1.f ? MovingSpread : 0.f), AimSpread, AimAlpha);
	const FVector Direction = FMath::VRandCone(View.GetUnitAxis(EAxis::X), FMath::DegreesToRadians(FMath::Max(Spread, 0.f)));
	FCollisionQueryParams Query(SCENE_QUERY_STAT(PlayerPistolShot), false, Character);
	FHitResult Hit;
	const FVector Start = View.GetLocation();
	// The same channel as melee: it stops at walls and at living zombies.
	if (World->LineTraceSingleByChannel(Hit, Start, Start + Direction * FMath::Max(PistolRange, 1.f), ECC_Camera, Query) && Hit.GetActor())
	{
		FCombatImpactDamageEvent Event;
		Event.Damage = FMath::Max(PistolDamage, 0.f);
		Event.HitInfo = Hit;
		Event.ShotDirection = Direction;
		Event.DamageTypeClass = UDamageType::StaticClass();
		Event.ImpactStrength = FMath::Max(PistolImpact, 0.f);
		Hit.GetActor()->TakeDamage(Event.Damage, Event, Character->GetController(), Character);
	}

	PlayArms(FireClip, FireClip ? FireClip->GetPlayLength() : 0, .02f, .1f);
	if (FireSound) UGameplayStatics::PlaySoundAtLocation(this, FireSound, PistolView->GetSocketLocation(MuzzleSocket), .8f, 1.3f);
	MuzzleFlash->SetVisibility(true);
	FlashRemaining = .05f;
	if (!Character->IsDebugInvisibleToZombies())
		UAISense_Hearing::ReportNoiseEvent(this, Character->GetActorLocation(), ShotLoudness, Character, 0, TEXT("Gunshot"));
	if (auto* Player = Cast<APlayerController>(Character->GetController()))
	{
		FRotator Aim = Player->GetControlRotation();
		Aim.Pitch = FMath::Min(FRotator::NormalizeAxis(Aim.Pitch) + RecoilPitch, 89.f);
		Aim.Yaw += FMath::FRandRange(-.25f, .25f) * RecoilPitch;
		Player->SetControlRotation(Aim);
	}
	return true;
}

void UPlayerWeaponComponent::SetAiming(bool bNewAiming)
{
	bWantsAim = bNewAiming && Weapon == EHeldWeapon::Pistol;
}

bool UPlayerWeaponComponent::IsAiming() const
{
	return bWantsAim && Weapon == EHeldWeapon::Pistol && !IsReloading();
}

bool UPlayerWeaponComponent::StartReload()
{
	RefreshHeldItem();
	if (Weapon != EHeldWeapon::Pistol || !Character->IsAlive() || Use->IsBackpackActive() || ReadyIn > 0 || IsReloading()
		|| GetLoadedRounds() >= GetMagazineSize()) return false;
	ReloadRemaining = FMath::Max(ReloadSeconds, .1f);
	PlayArms(ReloadClip, ReloadRemaining, .05f, .1f);
	return true;
}

void UPlayerWeaponComponent::FinishReload()
{
	ReloadRemaining = 0;
	SetMagazineVisible(true);
	// Spare rounds are not items yet, so a reload always fills the magazine.
	if (Use->Inventory) Use->Inventory->SetLoadedRounds(WeaponItem, GetMagazineSize());
}

void UPlayerWeaponComponent::CancelActions()
{
	bWantsAim = false;
	if (!IsReloading()) return;
	ReloadRemaining = 0;
	SetMagazineVisible(true);
	if (UAnimInstance* Anim = Character ? Character->GetFirstPersonMesh()->GetAnimInstance() : nullptr) Anim->StopSlotAnimation(.15f, ArmsSlot);
}

void UPlayerWeaponComponent::SetMagazineVisible(bool bVisible)
{
	for (USkeletalMeshComponent* Gun : { PistolView.Get(), PistolBody.Get() })
	{
		if (!Gun || Gun->IsBoneHiddenByName(MagazineBone) == !bVisible) continue;
		if (bVisible) Gun->UnHideBoneByName(MagazineBone);
		else Gun->HideBoneByName(MagazineBone, PBO_None);
	}
}

void UPlayerWeaponComponent::UpdateCamera(float Seconds)
{
	auto* Camera = Character->GetFirstPersonCameraComponent();
	if (bMeasureEyeSwap)
	{
		// The new pose is evaluated by now; start from where the eye was and ease to the new place.
		EyeCorrection = (EyeBeforeSwap - (Camera->GetComponentLocation() - Character->GetActorLocation())).GetClampedToMaxSize(20.f);
		bMeasureEyeSwap = false;
	}
	EyeCorrection = FMath::VInterpTo(EyeCorrection, FVector::ZeroVector, Seconds, 12.f);
	if (EyeCorrection.SizeSquared() < .0001f) EyeCorrection = FVector::ZeroVector;
	AimAlpha = FMath::FInterpConstantTo(AimAlpha, IsAiming() ? 1.f : 0.f, Seconds, 1.f / FMath::Max(AimSeconds, .01f));
	const float Alpha = FMath::SmoothStep(0.f, 1.f, AimAlpha);
	Camera->ClearAdditiveOffset();
	Camera->SetFirstPersonFieldOfView(BaseViewModelFOV - Alpha * AimZoom * .5f);
	if (Alpha <= 0 && EyeCorrection.IsZero()) return;
	const FQuat ViewRotation = Character->GetController() ? Character->GetControlRotation().Quaternion() : Camera->GetComponentQuat();
	Camera->AddAdditiveOffset(FTransform(ViewRotation.UnrotateVector(EyeCorrection) + AimEyeOffset * Alpha), -AimZoom * Alpha);
}

void UPlayerWeaponComponent::Advance(float Seconds)
{
	if (!Character || !Use || !FMath::IsFinite(Seconds) || Seconds <= 0) return;
	RefreshHeldItem();
	ReadyIn = FMath::Max(0.f, ReadyIn - Seconds);
	if (FlashRemaining > 0 && (FlashRemaining -= Seconds) <= 0) MuzzleFlash->SetVisibility(false);
	if (IsReloading())
	{
		ReloadRemaining -= Seconds;
		if (ReloadRemaining <= 0) FinishReload();
		else
		{
			const float Done = 1.f - ReloadRemaining / FMath::Max(ReloadSeconds, .1f);
			SetMagazineVisible(Done < .22f || Done > .5f);
		}
	}
	KeepKnifeReady();
	UpdateArmPitch();
	UpdateCamera(Seconds);
}

void UPlayerWeaponComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction* Tick)
{
	Super::TickComponent(Delta, Type, Tick);
	Advance(Delta);
}

void UPlayerWeaponComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	CancelActions();
	Super::EndPlay(Reason);
}
