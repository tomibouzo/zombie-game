#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Characters/prototype3Character.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Gameplay/AI/Zombies/ZombieCharacter.h"
#include "Gameplay/Combat/Melee/PlayerMeleeComponent.h"
#include "Gameplay/Combat/Weapons/PlayerWeaponComponent.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Gameplay/Player/Vitals/PlayerVitalsComponent.h"
#include "Misc/ScopeExit.h"
#include "UI/Inventory/InventoryInputSettings.h"
#include "UObject/StrongObjectPtr.h"

struct FPlayerWeaponTestAccess
{
	static USkeletalMeshComponent* Gun(const UPlayerWeaponComponent& Weapon) { return Weapon.PistolView; }
	static const TArray<TObjectPtr<UStaticMeshComponent>>& Parts(const UPlayerWeaponComponent& Weapon) { return Weapon.ItemParts; }
	static UPrimitiveComponent* KnifeTip(const UPlayerWeaponComponent& Weapon) { return Weapon.KnifeParts[4]; }
};

namespace
{
/** The real player Blueprint in its own world, without starting Play. */
struct FWeaponRange
{
	UWorld* World = nullptr;
	Aprototype3Character* Player = nullptr;
	APlayerController* Controller = nullptr;
	UPlayerWeaponComponent* Weapon = nullptr;
	UPlayerMeleeComponent* Melee = nullptr;
	UPlayerItemUseComponent* Use = nullptr;

	FWeaponRange()
	{
		const auto Init = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
			.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
		World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->BeginPlay();
		UClass* Type = LoadClass<Aprototype3Character>(nullptr, TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter.BP_FirstPersonCharacter_C"));
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Player = World->SpawnActor<Aprototype3Character>(Type, FVector(0, 0, 200), FRotator::ZeroRotator, Params);
		if (!Player) return;
		// Nothing is rendered here, so poses must be requested explicitly.
		for (USkeletalMeshComponent* Mesh : { Player->GetMesh(), Player->GetFirstPersonMesh() })
			Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		if (!Player->HasActorBegunPlay()) Player->DispatchBeginPlay();
		Player->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		Controller = World->SpawnActor<APlayerController>();
		Controller->Possess(Player);
		Weapon = Player->FindComponentByClass<UPlayerWeaponComponent>();
		Melee = Player->FindComponentByClass<UPlayerMeleeComponent>();
		Use = Player->FindComponentByClass<UPlayerItemUseComponent>();
	}
	~FWeaponRange()
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	}
	void Run(float Seconds)
	{
		for (float Time = 0; Time < Seconds - .001f; Time += 1.f / 60.f) { ++GFrameCounter; World->Tick(LEVELTICK_All, 1.f / 60.f); }
	}
	FGuid Find(FName Id) const
	{
		for (const FInventoryEntry& Entry : Use->Inventory->GetEntries()) if (Entry.Item.Definition->ItemId == Id) return Entry.Item.InstanceId;
		return FGuid();
	}
	bool Take(FGuid Id)
	{
		Use->BeginOpenBackpack(false);
		Use->Advance(1.f);
		const bool bTaken = Use->EquipToHands(Id);
		Use->CloseBackpack();
		return bTaken && Use->GetHeldId() == Id;
	}
	/** Relative to what the player sees: forward, right, up. */
	FVector Seen(const FVector& Point) const
	{
		FMinimalViewInfo View;
		Player->GetFirstPersonCameraComponent()->GetCameraView(0, View);
		return View.Rotation.UnrotateVector(Point - View.Location);
	}
	FVector Hand() const { return Seen(Player->GetFirstPersonMesh()->GetSocketLocation(TEXT("hand_r"))); }
	void Look(float Pitch)
	{
		Controller->SetControlRotation(FRotator(Pitch, 0, 0));
		Run(.4f);
	}
	AZombieCharacter* Zombie(float Distance) const
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* Result = World->SpawnActor<AZombieCharacter>(FVector(Distance, 0, 200), FRotator(0, 180, 0), Params);
		if (Result && !Result->HasActorBegunPlay()) Result->DispatchBeginPlay();
		if (Result) Result->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		return Result;
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerPistolTest, "Prototype.Combat.Pistol",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerPistolTest::RunTest(const FString&)
{
	FWeaponRange Range;
	if (!TestTrue(TEXT("Player ready"), Range.Player && Range.Weapon && Range.Use && Range.Use->Inventory)) return false;
	auto& Weapon = *Range.Weapon;
	auto& Use = *Range.Use;
	const FGuid Pistol = Range.Find(TEXT("Pistol"));
	UClass* const UnarmedBody = Range.Player->GetMesh()->GetAnimClass();
	Range.Run(.3f);
	TestFalse(TEXT("Empty hands cannot fire"), Weapon.TryFire());
	if (!TestTrue(TEXT("Pistol taken"), Range.Take(Pistol))) return false;
	TestTrue(TEXT("Pistol recognised"), Weapon.GetWeapon() == EHeldWeapon::Pistol);
	TestTrue(TEXT("Armed body animation"), Range.Player->GetMesh()->GetAnimClass() != UnarmedBody);
	TestTrue(TEXT("Pistol model shown"), FPlayerWeaponTestAccess::Gun(Weapon)->IsVisible());
	TestEqual(TEXT("A new pistol is loaded"), Weapon.GetLoadedRounds(), 10);
	TestFalse(TEXT("No shot while drawing"), Weapon.TryFire());
	Range.Run(1.f);

	// The grip, the sights and the reload stay in place on screen while looking down, ahead and up.
	auto* const Gun = FPlayerWeaponTestAccess::Gun(Weapon);
	auto ReloadHand = [&](float Pitch)
	{
		Range.Look(Pitch);
		Use.Inventory->SetLoadedRounds(Pistol, 3);
		Weapon.StartReload();
		Range.Run(.8f);
		const FVector Result = Range.Hand();
		Range.Run(1.4f);
		return Result;
	};
	const FVector Grip = Range.Hand(), ReloadGrip = ReloadHand(0);
	TestTrue(TEXT("Reloading moves the pistol"), !ReloadGrip.Equals(Grip, 3));
	for (const float Pitch : { -60.f, -30.f, 30.f, 60.f })
	{
		TestTrue(FString::Printf(TEXT("Reload looks the same at pitch %.0f"), Pitch), ReloadHand(Pitch).Equals(ReloadGrip, 3));
		TestTrue(FString::Printf(TEXT("Grip at pitch %.0f"), Pitch), Range.Hand().Equals(Grip, 1));
		Weapon.SetAiming(true);
		Range.Run(.4f);
		const FVector Muzzle = Range.Seen(Gun->GetSocketLocation(TEXT("Muzzle")));
		TestTrue(FString::Printf(TEXT("Sights centred at pitch %.0f"), Pitch), FMath::Abs(Muzzle.Y) < .5f && Muzzle.Z < -2 && Muzzle.Z > -6);
		Weapon.SetAiming(false);
	}
	Range.Look(0);
	Use.Inventory->SetLoadedRounds(Pistol, 10);

	auto* Zombie = Range.Zombie(600);
	if (!TestNotNull(TEXT("Target"), Zombie)) return false;
	Zombie->SetActorTickEnabled(false);
	const float Full = Zombie->Health;
	Weapon.SetAiming(true);
	Range.Run(.3f);
	TestTrue(TEXT("Aiming"), Weapon.IsAiming());
	Use.PressItemAction(false);
	TestEqual(TEXT("One round spent"), Weapon.GetLoadedRounds(), 9);
	TestEqual(TEXT("Shot damage"), Full - Zombie->Health, Weapon.PistolDamage);
	TestTrue(TEXT("A shot staggers"), Zombie->IsStaggered());
	Use.PressItemAction(false);
	TestEqual(TEXT("Shots need the fire interval"), Weapon.GetLoadedRounds(), 9);
	Range.Run(.35f);
	Range.Controller->SetControlRotation(FRotator::ZeroRotator);
	Range.Run(.05f);
	Use.PressItemAction(false);
	TestFalse(TEXT("Two shots kill a standard zombie"), Zombie->IsAlive());
	Zombie->Destroy();

	Range.Run(.35f);
	TestTrue(TEXT("Reload starts"), Weapon.StartReload());
	TestFalse(TEXT("Reloading lowers the aim"), Weapon.IsAiming());
	TestFalse(TEXT("No shot while reloading"), Weapon.TryFire());
	Range.Run(1.f);
	TestEqual(TEXT("Rounds arrive only at the end"), Weapon.GetLoadedRounds(), 8);
	Use.ClearHeld();
	TestEqual(TEXT("Interrupted reload adds nothing"), Use.Inventory->GetEntries().FindByPredicate([&](const auto& E) { return E.Item.InstanceId == Pistol; })->Item.LoadedRounds, 8);
	TestTrue(TEXT("Unarmed animation returns"), Range.Player->GetMesh()->GetAnimClass() == UnarmedBody);
	TestFalse(TEXT("Pistol model hidden"), FPlayerWeaponTestAccess::Gun(Weapon)->IsVisible());

	if (!TestTrue(TEXT("Pistol taken again"), Range.Take(Pistol))) return false;
	Range.Run(1.f);
	TestEqual(TEXT("The magazine is remembered"), Weapon.GetLoadedRounds(), 8);
	TestTrue(TEXT("Dropped"), Use.DropHeld());
	ADroppedItem* Floor = nullptr;
	for (TActorIterator<ADroppedItem> It(Range.World); It; ++It) if (It->GetItem().InstanceId == Pistol) Floor = *It;
	if (!TestNotNull(TEXT("Pistol on the floor"), Floor)) return false;
	TestEqual(TEXT("A dropped pistol keeps its rounds"), Floor->GetItem().LoadedRounds, 8);
	TestTrue(TEXT("Picked up"), Use.PickUpToHands(Floor));
	Range.Run(1.f);
	TestEqual(TEXT("Picked up with its rounds"), Weapon.GetLoadedRounds(), 8);
	TestTrue(TEXT("Reload"), Weapon.StartReload());
	Range.Run(2.1f);
	TestEqual(TEXT("Full magazine"), Weapon.GetLoadedRounds(), 10);
	TestFalse(TEXT("A full magazine does not reload"), Weapon.StartReload());
	for (int32 Shot = 0; Shot < 10; ++Shot) { TestTrue(TEXT("Shot"), Weapon.TryFire()); Range.Run(.35f); }
	TestFalse(TEXT("Empty"), Weapon.TryFire());
	TestEqual(TEXT("Never below zero"), Weapon.GetLoadedRounds(), 0);
	Range.Player->FindComponentByClass<UPlayerVitalsComponent>()->ApplyDamage(1000);
	TestTrue(TEXT("Death lowers the weapon"), Weapon.GetWeapon() == EHeldWeapon::None);

	using A = EInventoryControl;
	TStrongObjectPtr<UInventoryInputSettings> Settings(NewObject<UInventoryInputSettings>(GetTransientPackage()));
	Settings->ResetDefaults();
	TestEqual(TEXT("Reload key"), Settings->GetKey(A::Reload), EKeys::R);
	TestTrue(TEXT("Reload and build rotation share R safely"), Settings->Conflicts(A::Reload, EKeys::R).IsEmpty() && Settings->GetKey(A::BuildRotate) == EKeys::R);
	TestTrue(TEXT("Saved bindings keep their positions"), static_cast<int32>(A::Reload) == static_cast<int32>(A::ToggleFlashlight) + 1);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerKnifeTest, "Prototype.Combat.Knife",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerKnifeTest::RunTest(const FString&)
{
	FWeaponRange Range;
	if (!TestTrue(TEXT("Player ready"), Range.Player && Range.Weapon && Range.Melee && Range.Use && Range.Use->Inventory)) return false;
	auto& Use = *Range.Use;
	Range.Run(.3f);
	if (!TestTrue(TEXT("Knife taken"), Range.Take(Range.Find(TEXT("Knife"))))) return false;
	TestTrue(TEXT("Knife recognised"), Range.Weapon->GetWeapon() == EHeldWeapon::Knife);
	Range.Run(.6f);
	auto Tip = [&] { return Range.Seen(FPlayerWeaponTestAccess::KnifeTip(*Range.Weapon)->GetComponentLocation()); };
	auto ContactHand = [&](float Pitch)
	{
		Range.Look(Pitch);
		Range.Weapon->PlayKnifeSlash(.6f);
		Range.Run(.2f);
		const FVector Result = Range.Hand();
		Range.Run(.6f);
		return Result;
	};
	const FVector Grip = Range.Hand(), ReadyTip = Tip(), Contact = ContactHand(0);
	TestTrue(TEXT("The blade is in view"), ReadyTip.X > 30 && FMath::Abs(ReadyTip.Y) < ReadyTip.X * .6f && FMath::Abs(ReadyTip.Z) < ReadyTip.X * .4f);
	TestTrue(TEXT("The slash reaches forward"), Contact.X > Grip.X + 5);
	for (const float Pitch : { -60.f, -30.f, 30.f, 60.f })
	{
		TestTrue(FString::Printf(TEXT("Slash looks the same at pitch %.0f"), Pitch), ContactHand(Pitch).Equals(Contact, 3));
		TestTrue(FString::Printf(TEXT("Grip at pitch %.0f"), Pitch), Range.Hand().Equals(Grip, 1));
		const FVector Free = Range.Seen(Range.Player->GetFirstPersonMesh()->GetSocketLocation(TEXT("hand_l")));
		TestTrue(FString::Printf(TEXT("The free hand stays low at pitch %.0f"), Pitch), Free.Z < -18);
	}
	Range.Look(0);

	auto* Zombie = Range.Zombie(110);
	if (!TestNotNull(TEXT("Target"), Zombie)) return false;
	Zombie->SetActorTickEnabled(false);
	const float Full = Zombie->Health;
	const float Stamina = Range.Player->GetStaminaPercent();
	TestTrue(TEXT("Knife consumes the primary action"), Use.PressItemAction(false));
	Range.Melee->StopAttacking();
	TestTrue(TEXT("A slash costs stamina"), Range.Player->GetStaminaPercent() < Stamina);
	TestEqual(TEXT("No damage before contact"), Zombie->Health, Full);
	Range.Run(.6f);
	TestEqual(TEXT("One slash hits once"), Full - Zombie->Health, Range.Melee->KnifeDamage);
	TestFalse(TEXT("A knife does not stagger"), Zombie->IsStaggered());

	Range.Run(.1f);
	TestTrue(TEXT("Second slash"), Range.Melee->TryAttack());
	Use.ClearHeld();
	Range.Run(.4f);
	TestEqual(TEXT("Putting the knife away cancels the hit"), Full - Zombie->Health, Range.Melee->KnifeDamage);
	Range.Run(.5f);
	TestTrue(TEXT("Punches still work"), Range.Melee->TryAttack());
	Range.Run(.4f);
	TestEqual(TEXT("Punch damage is unchanged"), Full - Zombie->Health, Range.Melee->KnifeDamage + Range.Melee->UnarmedDamage);
	return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerHeldItemsTest, "Prototype.Combat.HeldItems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerHeldItemsTest::RunTest(const FString&)
{
	FWeaponRange Range;
	if (!TestTrue(TEXT("Player ready"), Range.Player && Range.Weapon && Range.Use && Range.Use->Inventory)) return false;
	auto& Use = *Range.Use;
	UClass* const UnarmedBody = Range.Player->GetMesh()->GetAnimClass();
	USkeletalMeshComponent* const View = Range.Player->GetFirstPersonMesh();
	Range.Run(.3f);
	auto Item = [&] { return Range.Seen(FPlayerWeaponTestAccess::Parts(*Range.Weapon)[0]->Bounds.Origin); };
	for (const FName Id : { FName(TEXT("Bandage")), FName(TEXT("CannedBeans")), FName(TEXT("WaterBottle")), FName(TEXT("ScrapMetal")), FName(TEXT("Flashlight")) })
	{
		const FString Name = Id.ToString();
		if (!TestTrue(Name + TEXT(" taken"), Range.Take(Range.Find(Id)))) return false;
		const auto& Parts = FPlayerWeaponTestAccess::Parts(*Range.Weapon);
		if (!TestTrue(Name + TEXT(" has a model for the view and the body"), Parts.Num() >= 2)) return false;
		TestTrue(Name + TEXT(" is attached to the hand"), Parts[0]->GetAttachParent() == View && Parts[0]->GetAttachSocketName() == TEXT("hand_r"));
		Range.Run(1.f);
		const FVector Rest = Item();
		TestTrue(Name + TEXT(" is in view"), Rest.X > 30 && FMath::Abs(Rest.Y) < Rest.X * .7f && FMath::Abs(Rest.Z) < Rest.X * .6f);
		TestTrue(Name + TEXT(" touches the hand"), FVector::Dist(Rest, Range.Hand()) < 20);
		for (const float Pitch : { -60.f, 60.f })
		{
			Range.Look(Pitch);
			TestTrue(FString::Printf(TEXT("%s stays in place at pitch %.0f"), *Name, Pitch), Item().Equals(Rest, 2));
		}
		Range.Look(0);
	}

	// The beam leaves the flashlight's lens and lands where the player looks.
	USpotLightComponent* Beam = nullptr;
	for (auto* Light : TInlineComponentArray<USpotLightComponent*>(Range.Player)) if (Light->GetName().StartsWith(TEXT("HeldItemLight"))) Beam = Light;
	if (!TestNotNull(TEXT("Beam"), Beam)) return false;
	TestFalse(TEXT("The beam starts off"), Beam->IsVisible());
	Use.PressItemAction(false);
	for (const float Pitch : { -60.f, 0.f, 60.f })
	{
		Range.Look(Pitch);
		const auto& Parts = FPlayerWeaponTestAccess::Parts(*Range.Weapon);
		const FVector Lens = Range.Seen(Parts[Parts.Num() / 2 - 1]->GetComponentLocation());
		const FVector Origin = Range.Seen(Beam->GetComponentLocation());
		const FVector Ahead = Range.Seen(Beam->GetComponentLocation() + Beam->GetForwardVector() * 1000);
		TestTrue(FString::Printf(TEXT("Beam on at pitch %.0f"), Pitch), Beam->IsVisible());
		TestTrue(FString::Printf(TEXT("The beam leaves the lens at pitch %.0f"), Pitch), Origin.Equals(Lens, 4));
		TestTrue(FString::Printf(TEXT("The beam is centred ahead at pitch %.0f"), Pitch), FMath::Abs(Ahead.Y) < 30 && FMath::Abs(Ahead.Z) < 30);
	}
	Range.Look(0);
	Use.ClearHeld();
	TestFalse(TEXT("Putting it away switches the beam off"), Beam->IsVisible());
	TestTrue(TEXT("Empty hands show nothing"), FPlayerWeaponTestAccess::Parts(*Range.Weapon).IsEmpty());
	TestTrue(TEXT("Unarmed animation returns"), Range.Player->GetMesh()->GetAnimClass() == UnarmedBody);

	// The bandage goes around the other arm, and releasing early brings it back.
	if (!TestTrue(TEXT("Bandage taken again"), Range.Take(Range.Find(TEXT("Bandage"))))) return false;
	Range.Run(1.f);
	auto OtherHand = [&] { return Range.Seen(View->GetSocketLocation(TEXT("hand_l"))); };
	const FVector Rest = Range.Hand(), OtherRest = OtherHand();
	auto* Vitals = Range.Player->FindComponentByClass<UPlayerVitalsComponent>();
	Vitals->ApplyDamage(50);
	Range.Run(.5f);
	TestTrue(TEXT("Use starts"), Use.PressItemAction(true) && Use.IsUsing());
	Range.Run(1.5f);
	TestTrue(TEXT("The wounded arm is raised"), OtherHand().Z > OtherRest.Z + 10);
	TestTrue(TEXT("The bandage moves across to it"), Range.Hand().Y < Rest.Y - 5);
	Use.ReleaseItemAction(true);
	Range.Run(.8f);
	TestTrue(TEXT("Releasing early returns both hands"), Range.Hand().Equals(Rest, 2) && OtherHand().Equals(OtherRest, 2));
	const float Hurt = Vitals->GetCurrentHealth();
	Use.PressItemAction(true);
	Range.Run(3.1f);
	TestEqual(TEXT("A finished bandage heals"), Vitals->GetCurrentHealth(), Hurt + 25);
	TestTrue(TEXT("The used bandage leaves the hand"), FPlayerWeaponTestAccess::Parts(*Range.Weapon).IsEmpty());
	return !HasAnyErrors();
}
#endif
