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
#include "Gameplay/Items/World/DroppedItem.h"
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
const FName PistolId(TEXT("Pistol"));

/** Where a gun's model meets the hand, where its barrel ends, and where the eye goes to look along its sights. */
struct FGunLook
{
	FName Id;
	/** In the model's own space: forward, right, up. */
	FVector Grip, Muzzle;
	/** In camera space, like the model: forward, right, up. UpdateSights keeps it exact. */
	FVector Eye;
	/** The top of the front sight, in the model's own space. For the pistol, seen from its muzzle. */
	FVector Sight;
};
const FGunLook GunLooks[] = {
	{ PistolId, FVector::ZeroVector, FVector::ZeroVector, FVector(0, 10.95, 1.8), FVector(0, 0, 4.4) },
	{ TEXT("MP7"), FVector(-4, 0, 2), FVector(22, 0, 7.3), FVector(0, 9.95, -2.4), FVector(10, 0, 12.4) },
	{ TEXT("M4"), FVector(-16, 0, .5), FVector(43, 0, 7.2), FVector(0, 9.95, -1), FVector(23.1, 0, 13.4) },
	{ TEXT("PumpShotgun"), FVector(-17, 0, -.5), FVector(48.5, 0, 5.4), FVector(0, 9.95, -5.3), FVector(45.5, 0, 7.8) } };
const FGunLook& GunLook(FName Id)
{
	for (const FGunLook& Look : GunLooks) if (Look.Id == Id) return Look;
	return GunLooks[1];
}
/** The grip socket's axes, seen from a gun model that points along +X. */
const FRotator GunInSocket(0, 90, 0);
FTransform GunGrip(FName Id)
{
	return FTransform(GunInSocket, -GunInSocket.RotateVector(GunLook(Id).Grip));
}
/** After a sprint the gun needs this long to point ahead again. */
constexpr float SprintReadySeconds = .25f;
/** The eye and the hand follow the sights slowly enough that the kick of a shot stays visible. */
constexpr float SightFollow = 12.f, MaxSightShift = 4.f, MaxSightTurn = 10.f;
/** How fast the shot cone follows a change of pace, in degrees per second. */
constexpr float MoveSpreadRate = 15.f;
/** Working the pump: when it starts after a shot, how long it takes, and how far it slides. */
constexpr float PumpDelay = .25f, PumpSeconds = .45f, PumpTravel = 7.f;

const FName BandageId(TEXT("Bandage"));
const FName FlashlightId(TEXT("Flashlight"));
// The mannequin's right hand: fingers point along -X, the thumb side is +Z and the palm faces +Y.
const FVector HandPalm(-9, 3, 0);
/** A handle lying diagonally across the closed palm: the knife and the flashlight. */
const FVector HandleAxis = FVector(-.85f, 0, .5f).GetSafeNormal();
/** From the flashlight's middle to just past its lens, along its handle. */
constexpr float FlashlightForward = 5.f, FlashlightLens = 11.f;

/** Where each item's model sits in the right hand. */
FTransform ItemGrip(FName Id)
{
	if (Id == FlashlightId) return FTransform(FQuat::FindBetweenNormals(FVector::UpVector, HandleAxis), HandPalm + HandleAxis * FlashlightForward);
	if (Id == BandageId) return FTransform(FVector(-6.5, 5, 1));
	if (Id == TEXT("WaterBottle")) return FTransform(FVector(-8.5, 4.5, 3));
	// Flat or large things hang from the closed hand.
	if (Id == TEXT("ScrapMetal")) return FTransform(FRotator(0, 0, 90), FVector(-13, 3, 9));
	if (Id == TEXT("Jacket")) return FTransform(FRotationMatrix::MakeFromXZ(FVector::UpVector, FVector::RightVector).ToQuat(), FVector(3.5, 4, -19));
	if (Id == TEXT("SmallBackpack")) return FTransform(FVector(-9, 6, -21));
	return FTransform(FVector(-8.5, 5, 0));
}

/** The view copy is seen only by its owner; the body copy only casts the owner's shadow. */
void ShowTo(UPrimitiveComponent* Part, bool bView)
{
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetCanEverAffectNavigation(false);
	Part->SetOnlyOwnerSee(bView);
	Part->SetOwnerNoSee(!bView);
	Part->SetCastShadow(!bView);
	Part->SetFirstPersonPrimitiveType(bView ? EFirstPersonPrimitiveType::FirstPerson : EFirstPersonPrimitiveType::WorldSpaceRepresentation);
}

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
	Find(PistolSprintClip, TEXT("/Game/Weapons/Pistol/Anims/AS_Pistol_Sprint.AS_Pistol_Sprint"));
	Find(KnifeDrawClip, TEXT("/Game/Weapons/Knife/Anims/AS_Knife_Draw.AS_Knife_Draw"));
	Find(KnifeReadyClip, TEXT("/Game/Weapons/Knife/Anims/AS_Knife_Ready.AS_Knife_Ready"));
	Find(SlashClip, TEXT("/Game/Weapons/Knife/Anims/AS_Knife_Slash.AS_Knife_Slash"));
	Find(ItemHoldClip, TEXT("/Game/Items/Anims/AS_Item_Hold.AS_Item_Hold"));
	Find(ItemDrawClip, TEXT("/Game/Items/Anims/AS_Item_Draw.AS_Item_Draw"));
	Find(FlashlightHoldClip, TEXT("/Game/Items/Anims/AS_Flashlight_Hold.AS_Flashlight_Hold"));
	Find(FlashlightDrawClip, TEXT("/Game/Items/Anims/AS_Flashlight_Draw.AS_Flashlight_Draw"));
	Find(BandageUseClip, TEXT("/Game/Items/Anims/AS_Bandage_Use.AS_Bandage_Use"));
	Find(ConsumeClip, TEXT("/Game/Items/Anims/AS_Item_Consume.AS_Item_Consume"));
	Find(FireSound, TEXT("/Game/Weapons/GrenadeLauncher/Audio/FirstPersonTemplateWeaponFire02.FirstPersonTemplateWeaponFire02"));
}

EHeldWeapon UPlayerWeaponComponent::WeaponType(const UItemDefinition* Definition)
{
	const auto* Primary = Definition ? Cast<UIntentItemActionData>(Definition->PrimaryAction) : nullptr;
	if (!Primary || !Primary->ActionTag.IsValid()) return EHeldWeapon::None;
	if (Primary->ActionTag == FGameplayTag::RequestGameplayTag(TEXT("Item.Action.MeleeAttack"), false)) return EHeldWeapon::Knife;
	if (Primary->ActionTag == FGameplayTag::RequestGameplayTag(TEXT("Item.Action.Fire"), false) && Definition->IsGun()) return EHeldWeapon::Gun;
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
	LongGunBodyClass = LoadClass<UAnimInstance>(nullptr, TEXT("/Game/Variant_Shooter/Anims/ABP_TP_Rifle.ABP_TP_Rifle_C"));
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
	auto Prepare = [](UPrimitiveComponent* Part, bool bView) { ShowTo(Part, bView); Part->SetVisibility(false); };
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
	const FQuat Direction = FRotationMatrix::MakeFromXZ(HandleAxis, FVector::CrossProduct(HandleAxis, FVector::RightVector)).ToQuat();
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
			Mesh->SetRelativeLocationAndRotation(HandPalm + HandleAxis * Part.Forward, Direction);
			Mesh->SetRelativeScale3D(Part.Size / 100.f);
			Prepare(Mesh, bView);
			Mesh->RegisterComponent();
			KnifeParts.Add(Mesh);
		}
	MuzzleFlash = NewObject<UPointLightComponent>(GetOwner(), TEXT("GunMuzzleFlash"));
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
	const FGuid NewItem = bHeld ? Entry.Item.InstanceId : FGuid();
	// An opened ammunition box stays in the hands as a sack: the same item, now with another definition.
	const UItemDefinition* NewDefinition = bHeld ? Entry.Item.Definition.Get() : nullptr;
	if (Weapon == NewWeapon && WeaponItem == NewItem && HeldDefinition == NewDefinition) return;
	CancelActions();
	HeldDefinition = NewDefinition;
	PumpTime = -1;
	ShotSpread = 0;
	SightTurn = FQuat::Identity;
	Weapon = NewWeapon;
	WeaponItem = NewItem;
	ShowItem(bHeld && Weapon == EHeldWeapon::None ? Entry.Item.Definition->ItemId : NAME_None);
	const bool bGun = Weapon == EHeldWeapon::Gun, bPistol = bGun && HeldDefinition->ItemId == PistolId, bKnife = Weapon == EHeldWeapon::Knife;
	PistolView->SetVisibility(bPistol);
	PistolBody->SetVisibility(bPistol);
	for (auto& Part : KnifeParts) Part->SetVisibility(bKnife);
	if (bGun) ShowGun();
	if (!bGun) { MuzzleFlash->SetVisibility(false); FlashRemaining = 0; }
	if (bPistol) UseAnimations(WeaponView, PistolBodyClass);
	else if (bGun) UseAnimations(WeaponView, LongGunBodyClass);
	else if (bKnife || !HeldItemId.IsNone()) UseAnimations(WeaponView, KnifeBodyClass);
	else UseAnimations(UnarmedView, UnarmedBody);
	// Already at the hip on the first frame, so the weapon is drawn instead of appearing.
	if (bGun) ReadyIn = PlayArms(GunDrawClip, .6f, 0, .1f) * .75f;
	else if (bKnife) ReadyIn = PlayArms(KnifeDrawClip, .4f, 0, .1f) * .75f;
	else ReadyIn = 0;
	if (!HeldItemId.IsNone()) PlayArms(HeldItemId == FlashlightId ? FlashlightDrawClip : ItemDrawClip, .4f, 0, .1f);
}

void UPlayerWeaponComponent::ShowItem(FName ItemId)
{
	for (UStaticMeshComponent* Part : ItemParts) if (Part) Part->DestroyComponent();
	ItemParts.Reset();
	PartPlaces.Reset();
	HeldItemId = ItemId;
	bShowingUse = false;
	if (ItemId.IsNone()) return;
	for (const bool bView : { true, false })
		for (UStaticMeshComponent* Part : ADroppedItem::AddModel(GetOwner(), bView ? Character->GetFirstPersonMesh() : Character->GetMesh(),
			TEXT("hand_r"), ItemId, ItemGrip(ItemId)))
		{
			ShowTo(Part, bView);
			// The body's own flashlight must not block the beam, which starts at the view's lens.
			if (ItemId == FlashlightId) Part->SetCastShadow(false);
			ItemParts.Add(Part);
		}
}

void UPlayerWeaponComponent::ShowGun()
{
	const FName Id = HeldDefinition->ItemId;
	const FGunLook& Look = GunLook(Id);
	EyeOffset = SightEye = Look.Eye;
	AimSeconds = HeldDefinition->Gun.AimSeconds;
	AimZoom = HeldDefinition->Gun.AimZoom;
	if (Id == PistolId)
	{
		GunHoldClip = nullptr; GunSprintClip = PistolSprintClip; GunDrawClip = PistolDrawClip; GunFireClip = FireClip; GunReloadClip = ReloadClip;
		MuzzleFlash->AttachToComponent(PistolView, FAttachmentTransformRules::SnapToTargetNotIncludingScale, MuzzleSocket);
		return;
	}
	auto Clip = [&](const TCHAR* Name)
	{
		const FString Asset = FString::Printf(TEXT("AS_%s_%s"), *Id.ToString(), Name);
		return LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/Weapons/%s/Anims/%s.%s"), *Id.ToString(), *Asset, *Asset));
	};
	GunHoldClip = Clip(TEXT("Hold")); GunSprintClip = Clip(TEXT("Sprint")); GunDrawClip = Clip(TEXT("Draw")); GunFireClip = Clip(TEXT("Fire")); GunReloadClip = Clip(TEXT("Reload"));
	const FTransform Grip = GunGrip(Id);
	for (const bool bView : { true, false })
		for (UStaticMeshComponent* Part : ADroppedItem::AddModel(GetOwner(), bView ? Character->GetFirstPersonMesh() : Character->GetMesh(), GripSocket, Id, Grip))
		{
			ShowTo(Part, bView);
			ItemParts.Add(Part);
			PartPlaces.Add(Part->GetRelativeTransform());
		}
	MuzzleFlash->AttachToComponent(Character->GetFirstPersonMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, GripSocket);
	MuzzleFlash->SetRelativeLocation(Grip.TransformPosition(Look.Muzzle));
	UpdateGunParts();
}

void UPlayerWeaponComponent::UpdateGunParts()
{
	FInventoryEntry Entry;
	if (!GetGun(Entry)) return;
	const bool bByHand = HeldDefinition->IsLoadedByHand();
	bool bMagazine = Entry.Item.Magazine != nullptr;
	if (IsReloading() && !bByHand)
	{
		const float Done = 1.f - ReloadRemaining / FMath::Max(HeldDefinition->Gun.ReloadSeconds, .1f);
		if (Done >= .22f) bMagazine = Done > .5f;
	}
	SetMagazineVisible(bMagazine);
	if (!bByHand) return;
	const float Phase = PumpTime < PumpDelay ? 0.f : FMath::Clamp((PumpTime - PumpDelay) / PumpSeconds, 0.f, 1.f);
	const FTransform Grip = GunGrip(HeldDefinition->ItemId);
	const FVector Slide = Grip.TransformVector(FVector(-PumpTravel * FMath::Sin(Phase * PI), 0, 0));
	for (int32 Index = 0; Index < PartPlaces.Num(); ++Index)
		if (ItemParts[Index] && ItemParts[Index]->GetName().StartsWith(TEXT("Pump")))
		{
			PartPlaces[Index].SetLocation(Grip.TransformPosition(ADroppedItem::PumpRest()) + Slide);
			ItemParts[Index]->SetRelativeLocation(PartPlaces[Index].GetLocation());
		}
}

void UPlayerWeaponComponent::UpdateItemUse()
{
	const bool bUsing = !HeldItemId.IsNone() && Use->IsUsing();
	if (bUsing == bShowingUse) return;
	bShowingUse = bUsing;
	if (bUsing) PlayArms(HeldItemId == BandageId ? BandageUseClip : ConsumeClip, Use->GetUseSeconds(), .1f, .15f);
	else if (UAnimInstance* Anim = Character->GetFirstPersonMesh()->GetAnimInstance()) Anim->StopSlotAnimation(.2f, ArmsSlot);
}

void UPlayerWeaponComponent::PointLight()
{
	if (HeldItemId != FlashlightId || !Use->IsHeldLightOn()) return;
	const FTransform View = ViewTransform();
	const FVector Eye = View.GetLocation(), Look = View.GetUnitAxis(EAxis::X);
	FVector Lens = (ItemGrip(FlashlightId) * Character->GetFirstPersonMesh()->GetSocketTransform(TEXT("hand_r"), RTS_World))
		.TransformPosition(FVector(0, 0, FlashlightLens));
	// Never inside a wall, which would swallow the beam.
	FHitResult Wall;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HeldLight), false, Character);
	if (GetWorld()->LineTraceSingleByChannel(Wall, Eye, Lens, ECC_Visibility, Query)) Lens = FMath::Lerp(Eye, Wall.Location, .85f);
	// The beam crosses the centre of the view ahead, wherever the hand sways.
	Use->PointHeldLight(Lens, Eye + Look * 1000.f);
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

void UPlayerWeaponComponent::KeepReady()
{
	UAnimInstance* Anim = Character->GetFirstPersonMesh()->GetAnimInstance();
	if (!Anim) return;
	UAnimSequence* Ready = Weapon == EHeldWeapon::Knife ? KnifeReadyClip.Get()
		: Weapon == EHeldWeapon::Gun ? (Character->IsSprinting() ? GunSprintClip.Get() : GunHoldClip.Get()) : HeldItemId.IsNone() ? nullptr
		: HeldItemId == FlashlightId ? FlashlightHoldClip.Get() : ItemHoldClip.Get();
	// Every other arm clip starts and ends in this pose, so it takes over while they blend out.
	UAnimMontage* Playing = Anim->GetCurrentActiveMontage();
	if (Playing && (Playing != ReadyMontage || Ready == ReadyClip)) return;
	ReadyClip = Ready;
	if (Ready) ReadyMontage = Anim->PlaySlotAnimationAsDynamicMontage(Ready, ArmsSlot, Playing ? .2f : .08f, .08f, 1.f, 100);
	else if (Playing) Anim->Montage_Stop(.2f, Playing);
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

bool UPlayerWeaponComponent::GetGun(FInventoryEntry& Entry) const
{
	return Weapon == EHeldWeapon::Gun && HeldDefinition && Use && Use->Inventory && Use->Inventory->GetItem(WeaponItem, Entry);
}

int32 UPlayerWeaponComponent::GetLoadedRounds() const
{
	FInventoryEntry Entry;
	return GetGun(Entry) ? Entry.Item.GetRounds() : 0;
}

int32 UPlayerWeaponComponent::GetMagazineSize() const
{
	FInventoryEntry Entry;
	return GetGun(Entry) ? Entry.Item.GetCapacity() : 0;
}

void UPlayerWeaponComponent::SetTrigger(bool bPressed)
{
	bTrigger = bPressed;
	if (!bPressed) return;
	// Shells already loaded stay in the gun.
	if (IsReloading() && HeldDefinition && HeldDefinition->IsLoadedByHand() && GetLoadedRounds() > 0) StopReload();
	TryFire();
}

bool UPlayerWeaponComponent::TryFire()
{
	RefreshHeldItem();
	UWorld* World = GetWorld();
	if (!World || Weapon != EHeldWeapon::Gun || !Character->IsAlive() || Use->IsBackpackActive() || Character->IsSprinting() || ReadyIn > 0 || IsReloading()) return false;
	const FGunStats& Stats = HeldDefinition->Gun;
	const int32 Rounds = GetLoadedRounds();
	ReadyIn = FMath::Max(Stats.FireInterval, .03f);
	if (Rounds <= 0)
	{
		bTrigger = false;
		ReadyIn = FMath::Max(ReadyIn, .3f);
		// The long guns have no dry fire motion: the hammer falls and nothing moves.
		if (!GunHoldClip) PlayArms(DryFireClip, .4f, .03f, .1f);
		Use->Status = HeldDefinition->DisplayName.ToString() + (GetMagazineSize() > 0 ? TEXT(" is empty.") : TEXT(" has no magazine."));
		return false;
	}
	// Spend the round first: damage listeners may react to the shot.
	if (!Use->Inventory->SetLoadedRounds(WeaponItem, Rounds - 1)) return false;

	const FTransform View = ViewTransform();
	const float Spread = GetSpread();
	FCollisionQueryParams Query(SCENE_QUERY_STAT(PlayerShot), false, Character);
	const FVector Start = View.GetLocation();
	// Pellets that reach the same target count as one hit, so together they can stagger it.
	TArray<FCombatImpactDamageEvent, TInlineAllocator<4>> Hits;
	for (int32 Pellet = 0; Pellet < FMath::Max(Stats.Pellets, 1); ++Pellet)
	{
		const FVector Direction = FMath::VRandCone(View.GetUnitAxis(EAxis::X), FMath::DegreesToRadians(FMath::Max(Spread, 0.f)));
		FHitResult Hit;
		// The same channel as melee: it stops at walls and at living zombies.
		if (!World->LineTraceSingleByChannel(Hit, Start, Start + Direction * FMath::Max(Stats.Range, 1.f), ECC_Camera, Query) || !Hit.GetActor()) continue;
		auto* Event = Hits.FindByPredicate([&](const auto& Other) { return Other.HitInfo.GetActor() == Hit.GetActor(); });
		if (!Event)
		{
			Event = &Hits.AddDefaulted_GetRef();
			Event->HitInfo = Hit;
			Event->ShotDirection = Direction;
			Event->DamageTypeClass = UDamageType::StaticClass();
		}
		Event->Damage += FMath::Max(Stats.Damage, 0.f);
		Event->ImpactStrength += FMath::Max(Stats.Impact, 0.f);
	}
	// Kept past the damage below, which may put the gun away.
	const float Loudness = Stats.Loudness, Recoil = Stats.RecoilPitch;
	ShotSpread = FMath::Min(ShotSpread + Stats.SpreadPerShot, Stats.MaxShotSpread);
	SinceShot = 0;
	PlayArms(GunFireClip, GunFireClip ? GunFireClip->GetPlayLength() : 0, .02f, .1f);
	PumpTime = 0;
	if (FireSound) UGameplayStatics::PlaySoundAtLocation(this, FireSound, MuzzleFlash->GetComponentLocation(), .8f, Stats.SoundPitch);
	MuzzleFlash->SetVisibility(true);
	FlashRemaining = .05f;
	if (!Character->IsDebugInvisibleToZombies())
		UAISense_Hearing::ReportNoiseEvent(this, Character->GetActorLocation(), Loudness, Character, 0, TEXT("Gunshot"));
	for (const FCombatImpactDamageEvent& Event : Hits)
		if (AActor* Target = Event.HitInfo.GetActor()) Target->TakeDamage(Event.Damage, Event, Character->GetController(), Character);
	Kick(Recoil);
	return true;
}

void UPlayerWeaponComponent::Kick(float RecoilPitch)
{
	if (auto* Player = Cast<APlayerController>(Character->GetController()))
	{
		FRotator Aim = Player->GetControlRotation();
		Aim.Pitch = FMath::Min(FRotator::NormalizeAxis(Aim.Pitch) + RecoilPitch, 89.f);
		Aim.Yaw += FMath::FRandRange(-.25f, .25f) * RecoilPitch;
		Player->SetControlRotation(Aim);
	}
}

void UPlayerWeaponComponent::SetAiming(bool bNewAiming)
{
	bWantsAim = bNewAiming && Weapon == EHeldWeapon::Gun;
}

bool UPlayerWeaponComponent::IsAiming() const
{
	return bWantsAim && Weapon == EHeldWeapon::Gun && !IsReloading();
}

bool UPlayerWeaponComponent::StartReload()
{
	RefreshHeldItem();
	FInventoryEntry Gun, Source;
	if (!GetGun(Gun) || !Character->IsAlive() || Use->IsBackpackActive() || ReadyIn > 0 || IsReloading()) return false;
	const bool bByHand = HeldDefinition->IsLoadedByHand();
	const int32 Rounds = Gun.Item.GetRounds();
	if (Gun.Item.GetCapacity() > 0 && Rounds >= Gun.Item.GetCapacity()) return false;
	ReloadSource = Use->FindPocketAmmo(Gun.Item);
	if (!Use->Inventory->GetItem(ReloadSource, Source))
	{
		Use->ShowNotice(bByHand ? Gun.Item.GetRoundType()->DisplayName.ToString() + TEXT(": none in your pockets") : TEXT("No loaded magazine in your pockets"));
		return false;
	}
	if (!bByHand && Gun.Item.Magazine && Source.Item.GetRounds() <= Rounds)
	{
		Use->ShowNotice(TEXT("No fuller magazine in your pockets"));
		return false;
	}
	ReloadRemaining = FMath::Max(HeldDefinition->Gun.ReloadSeconds, .1f);
	PlayArms(GunReloadClip, ReloadRemaining, .05f, .1f);
	return true;
}

void UPlayerWeaponComponent::FinishReload()
{
	ReloadRemaining = 0;
	FInventoryEntry Gun, Source;
	if (!GetGun(Gun)) return;
	// The pockets may have changed since the reload began.
	if (!Use->Inventory->GetItem(ReloadSource, Source) || !Use->IsQuickPocket(Source.PocketId)) ReloadSource = Use->FindPocketAmmo(Gun.Item);
	if (HeldDefinition->IsLoadedByHand())
	{
		// One shell at a time, until the gun is full or the pockets are empty.
		if (Use->Inventory->MoveRounds(ReloadSource, WeaponItem, 1) > 0 && GetGun(Gun) && Gun.Item.GetRoom() > 0
			&& Use->FindPocketAmmo(Gun.Item).IsValid()) StartReload();
	}
	else if (ReloadSource.IsValid() && Use->Inventory->SwapMagazine(WeaponItem, ReloadSource) != EInventoryResult::Success)
		Use->ShowNotice(TEXT("No room in the pocket for the old magazine"));
	UpdateGunParts();
}

void UPlayerWeaponComponent::StopReload()
{
	if (!IsReloading()) return;
	ReloadRemaining = 0;
	UpdateGunParts();
	if (UAnimInstance* Anim = Character ? Character->GetFirstPersonMesh()->GetAnimInstance() : nullptr) Anim->StopSlotAnimation(.15f, ArmsSlot);
}

void UPlayerWeaponComponent::CancelActions()
{
	bWantsAim = bTrigger = false;
	StopReload();
}

void UPlayerWeaponComponent::SetMagazineVisible(bool bVisible)
{
	for (USkeletalMeshComponent* Gun : { PistolView.Get(), PistolBody.Get() })
	{
		if (!Gun || Gun->IsBoneHiddenByName(MagazineBone) == !bVisible) continue;
		if (bVisible) Gun->UnHideBoneByName(MagazineBone);
		else Gun->HideBoneByName(MagazineBone, PBO_None);
	}
	for (UStaticMeshComponent* Part : ItemParts)
		if (Part && Weapon == EHeldWeapon::Gun && Part->GetName().StartsWith(TEXT("Magazine"))) Part->SetVisibility(bVisible);
}

float UPlayerWeaponComponent::GetSpread() const
{
	if (Weapon != EHeldWeapon::Gun || !HeldDefinition) return 0;
	const FGunStats& Stats = HeldDefinition->Gun;
	return FMath::Max(0.f, FMath::Lerp(Stats.HipSpread + MoveSpread, Stats.AimSpread, AimAlpha) + ShotSpread * FMath::Lerp(1.f, Stats.AimedShotSpread, AimAlpha));
}

void UPlayerWeaponComponent::UpdateSpread(float Seconds)
{
	if (Weapon != EHeldWeapon::Gun || !HeldDefinition) { MoveSpread = ShotSpread = 0; return; }
	const FGunStats& Stats = HeldDefinition->Gun;
	const bool bMoving = Character->GetVelocity().SizeSquared2D() > 1.f, bFast = Character->IsRunning() || Character->IsSprinting();
	MoveSpread = FMath::FInterpConstantTo(MoveSpread, !bMoving ? 0.f : bFast ? Stats.RunningSpread : Stats.MovingSpread, Seconds, MoveSpreadRate);
	SinceShot += Seconds;
	// It narrows only after the gun could have fired again, so a held trigger keeps widening it.
	if (SinceShot > Stats.FireInterval + .05f) ShotSpread = FMath::Max(0.f, ShotSpread - Stats.SpreadRecovery * Seconds);
}

void UPlayerWeaponComponent::UpdateSights(float Seconds)
{
	if (Weapon != EHeldWeapon::Gun || !HeldDefinition) return;
	const FGunLook& Look = GunLook(HeldDefinition->ItemId);
	const bool bPistol = Look.Id == PistolId;
	const auto* Camera = Character->GetFirstPersonCameraComponent();
	const FTransform View(Character->GetController() ? Character->GetControlRotation().Quaternion() : Camera->GetComponentQuat(), Camera->GetComponentLocation());
	const FTransform Socket = Character->GetFirstPersonMesh()->GetSocketTransform(GripSocket);
	FTransform Model = GunGrip(Look.Id);
	if (bPistol)
	{
		PistolView->SetRelativeRotation(FQuat::Identity);
		Model = PistolView->GetSocketTransform(MuzzleSocket).GetRelativeTransform(Socket);
	}
	// Turn the gun in the hand until it points where the player looks. The body's own arms lag behind steep views.
	const FVector Barrel = Socket.InverseTransformVectorNoScale(View.GetUnitAxis(EAxis::X)), Now = Model.GetUnitAxis(EAxis::X);
	FQuat Turn = FQuat::FindBetweenNormals(Now, Barrel);
	if (Turn.GetAngle() > FMath::DegreesToRadians(MaxSightTurn)) Turn = FQuat(Turn.GetRotationAxis(), FMath::DegreesToRadians(MaxSightTurn));
	const float Alpha = FMath::SmoothStep(0.f, 1.f, AimAlpha);
	SightTurn = Alpha <= 0 ? Turn : FMath::QInterpTo(SightTurn, Turn, Seconds, SightFollow);
	const FQuat Applied = FQuat::Slerp(FQuat::Identity, SightTurn, Alpha);
	if (bPistol) PistolView->SetRelativeRotation(Applied);
	else for (int32 Index = 0; Index < PartPlaces.Num(); ++Index)
		if (ItemParts[Index] && ItemParts[Index]->FirstPersonPrimitiveType == EFirstPersonPrimitiveType::FirstPerson)
			ItemParts[Index]->SetRelativeTransform(PartPlaces[Index] * FTransform(Applied));
	// Then put the eye behind the front sight.
	const FVector Sight = View.InverseTransformPosition(Socket.TransformPosition(Applied.RotateVector(Model.TransformPosition(Look.Sight))));
	const FVector Eye = EyeOffset + (FVector(0, Sight.Y, Sight.Z) - EyeOffset).GetClampedToMaxSize(MaxSightShift);
	SightEye = Alpha <= 0 ? Eye : FMath::VInterpTo(SightEye, Eye, Seconds, SightFollow);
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
	UpdateSights(Seconds);
	const float Alpha = FMath::SmoothStep(0.f, 1.f, AimAlpha);
	Camera->ClearAdditiveOffset();
	Camera->SetFirstPersonFieldOfView(BaseViewModelFOV - Alpha * AimZoom * .5f);
	if (Alpha <= 0 && EyeCorrection.IsZero()) return;
	const FQuat ViewRotation = Character->GetController() ? Character->GetControlRotation().Quaternion() : Camera->GetComponentQuat();
	Camera->AddAdditiveOffset(FTransform(ViewRotation.UnrotateVector(EyeCorrection) + SightEye * Alpha), -AimZoom * Alpha);
}

void UPlayerWeaponComponent::Advance(float Seconds)
{
	if (!Character || !Use || !FMath::IsFinite(Seconds) || Seconds <= 0) return;
	RefreshHeldItem();
	float Wait = ReadyIn - Seconds;
	// Shots that fell due during this frame are not lost, so the rate of fire does not depend on the frame rate.
	for (int32 Shot = 0; Shot < 8 && bTrigger && Wait <= 0 && Weapon == EHeldWeapon::Gun && HeldDefinition->Gun.bAutomatic; ++Shot)
	{
		ReadyIn = 0;
		if (!TryFire()) { Wait = ReadyIn; break; }
		Wait += ReadyIn;
	}
	ReadyIn = FMath::Max(0.f, Wait);
	if (Weapon == EHeldWeapon::Gun && Character->IsSprinting()) ReadyIn = FMath::Max(ReadyIn, SprintReadySeconds);
	if (PumpTime >= 0 && (PumpTime += Seconds) > PumpDelay + PumpSeconds) PumpTime = -1;
	if (FlashRemaining > 0 && (FlashRemaining -= Seconds) <= 0) MuzzleFlash->SetVisibility(false);
	if (IsReloading())
	{
		ReloadRemaining -= Seconds;
		if (ReloadRemaining <= 0) FinishReload();
	}
	UpdateGunParts();
	UpdateItemUse();
	KeepReady();
	UpdateArmPitch();
	UpdateSpread(Seconds);
	UpdateCamera(Seconds);
	PointLight();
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
