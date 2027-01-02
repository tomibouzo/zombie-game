#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Characters/prototype3Character.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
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
#include "Gameplay/Player/Inventory/InventoryTestPile.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Gameplay/Player/Vitals/PlayerVitalsComponent.h"
#include "Misc/ScopeExit.h"
#include "UI/Inventory/InventoryDemoData.h"
#include "UI/Inventory/InventoryInputSettings.h"
#include "UI/Inventory/SInventoryPanel.h"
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
	FInventoryEntry Get(FGuid Id) const
	{
		FInventoryEntry Entry;
		Use->Inventory->GetItem(Id, Entry);
		return Entry;
	}
	/** Adds an item to a storage wherever it fits. */
	FGuid Add(FName Id, FName Pocket, int32 Quantity = 1) const
	{
		for (const FInventoryItemProfile& Profile : InventoryDemo::AmmoProfiles())
		{
			if (Profile.Definition->ItemId != Id) continue;
			const FItemInstance Item = FItemInstance::Create(Profile.Definition, Quantity);
			FVector2D Place;
			if (Pocket == UPlayerItemUseComponent::HandsPocketId())
				for (const double Y : { 5000., 5400., 5800. })
					if (Use->Inventory->AddItem(Item, Profile.Id, Pocket, FVector2D(5000, Y), 0) == EInventoryResult::Success) return Item.InstanceId;
			for (const double Angle : { 0., 90. })
				for (Place.Y = 0; Place.Y < 700; Place.Y += 4)
					for (Place.X = 0; Place.X < 500; Place.X += 4)
						if (Use->Inventory->AddItem(Item, Profile.Id, Pocket, Place, Angle) == EInventoryResult::Success) return Item.InstanceId;
		}
		return FGuid();
	}
	/** Sets the rounds in the only loose pistol magazine. */
	void Spare(int32 Rounds) const { Use->Inventory->SetLoadedRounds(Find(TEXT("PistolMagazine")), Rounds); }
	int32 Count(FName Id) const
	{
		int32 Result = 0;
		for (const FInventoryEntry& Entry : Use->Inventory->GetEntries()) Result += Entry.Item.Definition->ItemId == Id ? 1 : 0;
		return Result;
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
	TestTrue(TEXT("Pistol recognised"), Weapon.GetWeapon() == EHeldWeapon::Gun);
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
		Range.Spare(10);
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
	TestEqual(TEXT("Shot damage"), Full - Zombie->Health, 30.f);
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
	Range.Spare(0);
	TestFalse(TEXT("An empty magazine is no use"), Weapon.StartReload());
	Range.Spare(8);
	TestFalse(TEXT("Nor is one with no more rounds than the gun"), Weapon.StartReload());
	Range.Spare(10);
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
	TestEqual(TEXT("The old magazine is in the pocket with its rounds"), Range.Get(Range.Find(TEXT("PistolMagazine"))).Item.GetRounds(), 8);
	TestFalse(TEXT("A full magazine does not reload"), Weapon.StartReload());
	Range.Spare(0);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerGunsTest, "Prototype.Combat.Guns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerGunsTest::RunTest(const FString&)
{
	FWeaponRange Range;
	if (!TestTrue(TEXT("Player ready"), Range.Player && Range.Weapon && Range.Use && Range.Use->Inventory)) return false;
	auto& Weapon = *Range.Weapon;
	auto& Use = *Range.Use;
	auto& Inventory = *Use.Inventory;
	USkeletalMeshComponent* const View = Range.Player->GetFirstPersonMesh();
	const FName Bag = TEXT("Backpack"), Pocket = UPlayerItemUseComponent::QuickPocketId(2);
	// Room to work with.
	for (const FInventoryEntry& Entry : Inventory.GetEntries())
		if (Entry.PocketId == Bag || Entry.PocketId == Pocket) { FItemInstance Removed; Inventory.RemoveItem(Entry.Item.InstanceId, Removed); }
	Range.Run(.3f);
	auto Part = [&](const TCHAR* Name) { return ADroppedItem::FindPart(TArray<UStaticMeshComponent*>(ToRawPtrTArrayUnsafe(FPlayerWeaponTestAccess::Parts(Weapon))), Name); };

	struct FExpected { FName Id, Magazine; int32 Capacity; int32 ShotsToKill; float PerSecond; };
	for (const FExpected& Gun : { FExpected{ TEXT("MP7"), TEXT("MP7Magazine"), 30, 5, 13.f }, FExpected{ TEXT("M4"), TEXT("M4Magazine"), 30, 2, 9.f },
		FExpected{ TEXT("PumpShotgun"), NAME_None, 5, 1, 1.f } })
	{
		const FString Name = Gun.Id.ToString() + TEXT(": ");
		// Only the MP7 is small enough to store. The other two are carried in the hands.
		const bool bStored = Gun.Id == TEXT("MP7");
		FGuid Id = Range.Add(Gun.Id, Bag);
		TestEqual(Name + TEXT("fits in the backpack"), Id.IsValid(), bStored);
		if (!bStored) Id = Range.Add(Gun.Id, UPlayerItemUseComponent::HandsPocketId());
		TestFalse(Name + TEXT("does not fit in a pocket"), Range.Add(Gun.Id, Pocket).IsValid());
		if (!TestTrue(Name + TEXT("taken"), Range.Take(Id))) return false;
		TestTrue(Name + TEXT("recognised"), Weapon.GetWeapon() == EHeldWeapon::Gun);
		TestEqual(Name + TEXT("a new gun is full"), Weapon.GetLoadedRounds(), Gun.Capacity);
		Range.Run(1.f);

		// Pointing ahead, in view, with the left hand under the front of the gun, at every view angle.
		UStaticMeshComponent* const Barrel = Part(TEXT("Barrel"));
		UStaticMeshComponent* const Support = Part(Gun.Id == TEXT("MP7") ? TEXT("Foregrip") : Gun.Id == TEXT("M4") ? TEXT("Handguard") : TEXT("Pump"));
		if (!TestTrue(Name + TEXT("parts"), Barrel && Support)) return false;
		for (const float Pitch : { -60.f, 0.f, 60.f })
		{
			Range.Look(Pitch);
			const FString At = FString::Printf(TEXT(" at pitch %.0f"), Pitch);
			const FVector Along = (Range.Seen(Barrel->GetComponentLocation() + Barrel->GetUpVector() * 100) - Range.Seen(Barrel->GetComponentLocation())).GetSafeNormal();
			TestTrue(Name + TEXT("points ahead") + At, FMath::Abs(Along.X) > .995f);
			const FVector Seen = Range.Seen(Barrel->GetComponentLocation());
			TestTrue(Name + TEXT("is in view") + At, Seen.X > 30 && FMath::Abs(Seen.Y) < Seen.X * .6f && FMath::Abs(Seen.Z) < Seen.X * .5f);
			TestTrue(Name + TEXT("left hand on the gun") + At, FVector::Dist(View->GetSocketLocation(TEXT("hand_l")), Support->GetComponentLocation()) < 14);
			Weapon.SetAiming(true);
			Range.Run(.5f);
			const FVector Sights = Range.Seen(Barrel->GetComponentLocation());
			TestTrue(Name + TEXT("sights centred") + At, FMath::Abs(Sights.Y) < .6f && Sights.Z < -1 && Sights.Z > -8);
			Weapon.SetAiming(false);
			Range.Run(.4f);
		}
		Range.Look(0);

		auto* Zombie = Range.Zombie(300);
		if (!TestNotNull(TEXT("Target"), Zombie)) return false;
		Zombie->SetActorTickEnabled(false);
		Weapon.SetAiming(true);
		Range.Run(.4f);
		int32 Shots = 0;
		while (Zombie->IsAlive() && Shots < 12)
		{
			Range.Controller->SetControlRotation(FRotator::ZeroRotator);
			Range.Run(.05f);
			if (Weapon.TryFire()) ++Shots;
		}
		TestEqual(Name + TEXT("shots to kill a standard zombie"), Shots, Gun.ShotsToKill);
		Zombie->Destroy();

		// Held trigger.
		Inventory.SetLoadedRounds(Id, Gun.Capacity);
		Range.Run(1.f);
		Use.PressItemAction(false);
		Range.Run(1.f);
		Use.ReleaseItemAction(false);
		const int32 Fired = Gun.Capacity - Weapon.GetLoadedRounds();
		TestTrue(Name + FString::Printf(TEXT("fired %d in a second"), Fired), Gun.Magazine.IsNone() ? Fired == 1 : FMath::Abs(Fired - Gun.PerSecond) <= 2);
		Range.Run(.5f);
		TestEqual(Name + TEXT("releasing stops"), Gun.Capacity - Weapon.GetLoadedRounds(), Fired);
		Range.Run(.5f);

		if (Gun.Magazine.IsNone())
		{
			Inventory.SetLoadedRounds(Id, 0);
			const FGuid Far = Range.Add(TEXT("Ammo12Gauge"), Bag, 6);
			TestFalse(Name + TEXT("shells in the backpack do not count"), Weapon.StartReload());
			const FGuid Near = Range.Add(TEXT("Ammo12Gauge"), Pocket, 3);
			TestTrue(Name + TEXT("loads from the pocket"), Weapon.StartReload());
			Range.Run(.9f);
			TestEqual(Name + TEXT("one shell at a time"), Weapon.GetLoadedRounds(), 1);
			Use.PressItemAction(false);
			Use.ReleaseItemAction(false);
			TestTrue(Name + TEXT("firing interrupts loading"), !Weapon.IsReloading() && Weapon.GetLoadedRounds() == 0);
			Range.Run(1.f);
			Weapon.StartReload();
			Range.Run(2.f);
			TestEqual(Name + TEXT("the remaining shells are loaded"), Weapon.GetLoadedRounds(), 2);
			TestFalse(Name + TEXT("the empty sack is gone"), Range.Get(Near).Item.IsValid());
			TestEqual(Name + TEXT("the backpack is untouched"), Range.Get(Far).Item.Quantity, 6);
			continue;
		}
		const FGuid Inside = Range.Get(Id).Item.MagazineId;
		const FGuid Full = Range.Add(Gun.Magazine, Bag);
		TestEqual(Name + TEXT("a new magazine is empty"), Range.Get(Full).Item.GetRounds(), 0);
		Inventory.SetLoadedRounds(Full, Gun.Capacity);
		TestFalse(Name + TEXT("a magazine in the backpack does not count"), Weapon.StartReload());
		const FGuid Wrong = Range.Find(TEXT("PistolMagazine"));
		Inventory.SetLoadedRounds(Wrong, 10);
		TestFalse(Name + TEXT("another gun's magazine does not count"), Weapon.StartReload());
		TestTrue(Name + TEXT("magazine moved to a pocket"), Use.BeginOpenBackpack(false));
		Use.Advance(1.f);
		TestTrue(Name + TEXT("magazine fits a pocket"), Use.Transfer(Full, Pocket));
		Use.CloseBackpack();
		const int32 Left = Weapon.GetLoadedRounds();
		TestTrue(Name + TEXT("reload starts"), Weapon.StartReload());
		Range.Run(1.f);
		Weapon.CancelActions();
		TestTrue(Name + TEXT("an interrupted reload changes nothing"), Weapon.GetLoadedRounds() == Left && Range.Get(Full).Item.GetRounds() == Gun.Capacity);
		Range.Run(.3f);
		Weapon.StartReload();
		Range.Run(3.f);
		TestEqual(Name + TEXT("reloaded"), Weapon.GetLoadedRounds(), Gun.Capacity);
		TestTrue(Name + TEXT("magazines traded places"), Range.Get(Id).Item.MagazineId == Full && Range.Get(Inside).PocketId == Pocket && Range.Get(Inside).Item.GetRounds() == Left);
		TestTrue(Name + TEXT("magazine taken out"), Use.RunMenuAction(Id));
		Range.Run(.1f);
		TestTrue(Name + TEXT("no magazine"), Weapon.GetMagazineSize() == 0 && Range.Get(Full).Item.GetRounds() == Gun.Capacity && !Part(TEXT("Magazine"))->IsVisible());
		TestFalse(Name + TEXT("cannot fire without one"), Weapon.TryFire());
		Range.Run(.5f);
		TestTrue(Name + TEXT("put back"), Weapon.StartReload());
		Range.Run(3.f);
		TestEqual(Name + TEXT("loaded again"), Weapon.GetLoadedRounds(), Gun.Capacity);
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGunHandlingTest, "Prototype.Combat.GunHandling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGunHandlingTest::RunTest(const FString&)
{
	// The game plays the compressed clips, which can differ from the originals that are used until they are ready.
	for (const TCHAR* Gun : { TEXT("Pistol"), TEXT("MP7"), TEXT("M4"), TEXT("PumpShotgun") })
		for (const TCHAR* Name : { TEXT("Hold"), TEXT("Sprint"), TEXT("Draw"), TEXT("Fire") })
		{
			if (FName(Gun) == TEXT("Pistol") && (FName(Name) == TEXT("Hold") || FName(Name) == TEXT("Fire"))) continue;
			const FString Asset = FString::Printf(TEXT("AS_%s_%s"), Gun, Name);
			auto* Clip = LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/Weapons/%s/Anims/%s.%s"), Gun, *Asset, *Asset));
			if (!TestNotNull(*Asset, Clip)) return false;
			Clip->CacheDerivedDataForCurrentPlatform();
			TestTrue(Asset + TEXT(" is compressed"), Clip->IsCompressedDataValid());
		}

	FWeaponRange Range;
	if (!TestTrue(TEXT("Player ready"), Range.Player && Range.Weapon && Range.Use && Range.Use->Inventory)) return false;
	auto& Weapon = *Range.Weapon;
	auto& Player = *Range.Player;
	auto* const Hands = Player.GetFirstPersonMesh();
	// A floor to walk, run and sprint on.
	auto* Floor = Range.World->SpawnActor<AStaticMeshActor>(FVector(0, 0, 80), FRotator::ZeroRotator);
	Floor->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->SetActorScale3D(FVector(500, 500, .2));
	Player.GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Range.Run(1.f);
	// Barrel direction in degrees right of and above the centre of the view.
	auto Barrel = [&]
	{
		FMinimalViewInfo View;
		Player.GetFirstPersonCameraComponent()->GetCameraView(0, View);
		FVector Along = Hands->GetSocketTransform(TEXT("HandGrip_R")).GetUnitAxis(EAxis::Y);
		for (const UStaticMeshComponent* Part : FPlayerWeaponTestAccess::Parts(Weapon))
			if (Part->GetName().StartsWith(TEXT("Barrel")) && Part->FirstPersonPrimitiveType == EFirstPersonPrimitiveType::FirstPerson) Along = Part->GetUpVector();
		if (FPlayerWeaponTestAccess::Gun(Weapon)->IsVisible()) Along = FPlayerWeaponTestAccess::Gun(Weapon)->GetSocketTransform(TEXT("Muzzle")).GetUnitAxis(EAxis::X);
		Along = View.Rotation.UnrotateVector(Along);
		if (Along.X < 0) Along *= -1;
		return FVector2D(FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X)), FMath::RadiansToDegrees(FMath::Atan2(Along.Z, Along.X)));
	};
	// Movement input needs a local player, which this world has not, so the pace is set directly.
	auto Move = [&](float Seconds) { for (float Time = 0; Time < Seconds; Time += 1.f / 60) { Player.DoMove(0, 1); Player.GetCharacterMovement()->Velocity = FVector(350, 0, 0); Range.Run(1.f / 60); } };
	for (const TCHAR* Id : { TEXT("Pistol"), TEXT("MP7"), TEXT("M4"), TEXT("PumpShotgun") })
	{
		const FString Name = FString(Id) + TEXT(": ");
		FGuid Gun = Range.Find(Id);
		if (!Gun.IsValid()) Gun = Range.Add(Id, UPlayerItemUseComponent::HandsPocketId());
		if (!TestTrue(Name + TEXT("taken"), Range.Take(Gun))) return false;
		const FGunStats Stats = Range.Get(Gun).Item.Definition->Gun;
		auto Ready = [&](const TCHAR* When)
		{
			const FVector2D Way = Barrel();
			TestTrue(Name + FString::Printf(TEXT("points ahead %s (%.1f right, %.1f up)"), When, Way.X, Way.Y), FMath::Abs(Way.X) < 2 && FMath::Abs(Way.Y) < 2);
		};
		Range.Run(1.5f);
		Ready(TEXT("standing"));
		TestEqual(Name + TEXT("standing spread"), Weapon.GetSpread(), Stats.HipSpread, .01f);

		// Aimed: the barrel and the front sight are on the centre of the view at every view angle.
		Weapon.SetAiming(true);
		for (const float Pitch : { -60.f, -30.f, 0.f, 45.f })
		{
			Range.Look(Pitch);
			Range.Run(.8f);
			const FVector2D Way = Barrel();
			TestTrue(Name + FString::Printf(TEXT("aimed at pitch %.0f (%.2f right, %.2f up)"), Pitch, Way.X, Way.Y), Way.GetAbsMax() < .5f);
			for (const UStaticMeshComponent* Part : FPlayerWeaponTestAccess::Parts(Weapon))
				if (Part->FirstPersonPrimitiveType == EFirstPersonPrimitiveType::FirstPerson && (Part->GetName().StartsWith(TEXT("FrontSight")) || Part->GetName().StartsWith(TEXT("Bead"))))
				{
					const FVector Top = Range.Seen(Part->GetComponentTransform().TransformPosition(FVector(0, 0, 50)));
					TestTrue(Name + FString::Printf(TEXT("front sight at pitch %.0f (%.2f right, %.2f up)"), Pitch, Top.Y, Top.Z), FMath::Abs(Top.Y) < .3f && FMath::Abs(Top.Z) < .3f);
				}
		}
		Range.Look(0);
		TestEqual(Name + TEXT("aimed spread"), Weapon.GetSpread(), Stats.AimSpread, .01f);
		TestTrue(Name + TEXT("aimed shot"), Weapon.TryFire());
		TestEqual(Name + TEXT("an aimed shot widens a little"), Weapon.GetSpread(), Stats.AimSpread + Stats.SpreadPerShot * Stats.AimedShotSpread, .01f);
		Weapon.SetAiming(false);
		Range.Look(0);
		Range.Run(2.5f);
		TestEqual(Name + TEXT("recovered"), Weapon.GetSpread(), Stats.HipSpread, .01f);
		TestTrue(Name + TEXT("shot from the hip"), Weapon.TryFire());
		TestEqual(Name + TEXT("a shot widens the cone"), Weapon.GetSpread(), Stats.HipSpread + FMath::Min(Stats.SpreadPerShot, Stats.MaxShotSpread), .01f);
		Range.Look(0);
		Range.Run(2.5f);
		Ready(TEXT("after shots"));

		Move(.6f);
		Ready(TEXT("walking"));
		const float Walking = Weapon.GetSpread();
		TestEqual(Name + TEXT("walking spread"), Walking, Stats.HipSpread + Stats.MovingSpread, .01f);
		Player.DoStartRun();
		Move(.8f);
		TestTrue(Name + TEXT("running"), Player.IsRunning());
		Ready(TEXT("running"));
		TestTrue(Name + TEXT("running spreads more than walking"), Weapon.GetSpread() > Walking + .5f);
		Player.DoEndRun();
		Player.DoStartSprint();
		Move(.8f);
		TestTrue(Name + TEXT("sprinting"), Player.IsSprinting());
		TestTrue(Name + TEXT("lowered while sprinting"), Barrel().GetAbsMax() > 10);
		const int32 Loaded = Weapon.GetLoadedRounds();
		Weapon.SetTrigger(true);
		Move(.5f);
		Weapon.SetTrigger(false);
		TestEqual(Name + TEXT("no shots while sprinting"), Weapon.GetLoadedRounds(), Loaded);
		Player.DoEndSprint();
		TestFalse(Name + TEXT("not ready at once"), Weapon.TryFire());
		Move(.5f);
		Ready(TEXT("after a sprint"));
		TestTrue(Name + TEXT("fires again"), Weapon.TryFire());
		Player.DoMove(0, 0);
		Range.Look(0);
		Range.Run(1.f);
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryAmmoTest, "Prototype.Inventory.Ammo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryAmmoTest::RunTest(const FString&)
{
	FWeaponRange Range;
	if (!TestTrue(TEXT("Player ready"), Range.Player && Range.Use && Range.Use->Inventory)) return false;
	auto& Use = *Range.Use;
	auto& Inventory = *Use.Inventory;
	const FName Bag = TEXT("Backpack"), Pocket = UPlayerItemUseComponent::QuickPocketId(2);
	TestEqual(TEXT("Every ammunition asset loads"), InventoryDemo::AmmoProfiles().Num(), 14);
	const FGuid Magazine = Range.Find(TEXT("PistolMagazine")), Box = Range.Find(TEXT("AmmoBox9mm"));
	if (!TestTrue(TEXT("The player starts with a spare magazine and a box"), Magazine.IsValid() && Box.IsValid())) return false;
	TestEqual(TEXT("The spare starts empty"), Range.Get(Magazine).Item.GetRounds(), 0);
	TestFalse(TEXT("Nothing to load it with yet"), Use.RunMenuAction(Magazine));
	TestFalse(TEXT("The closed backpack is out of reach"), Use.RunMenuAction(Box));

	// The real panel: right-click the box, press the button, then the same for the magazine.
	Use.BeginOpenBackpack(false);
	Use.Advance(1.f);
	TStrongObjectPtr<UInventoryInputSettings> Settings(NewObject<UInventoryInputSettings>(GetTransientPackage()));
	Settings->ResetDefaults();
	const auto Panel = SNew(SInventoryPanel).Inventory(&Inventory).ItemUse(&Use).Player(Range.Player).Controls(Settings.Get()).SaveControls(false);
	const FGeometry G = FGeometry::MakeRoot(FVector2D(1540, 940), FSlateLayoutTransform(1));
	auto Click = [&](FVector2D Point, FKey Key)
	{
		const FPointerEvent Event(0, Point, Point, TSet<FKey>(), Key, 0, FModifierKeysState());
		Panel->OnMouseButtonDown(G, Event);
		Panel->OnMouseButtonUp(G, Event);
	};
	const FVector2D InBag(40, 150), InPocket(500, 270);
	const FVector2D BoxAt = InBag + Range.Get(Box).Position;
	Click(BoxAt, EKeys::RightMouseButton);
	TestEqual(TEXT("Opening the menu changes nothing"), Range.Count(TEXT("AmmoBox9mm")), 1);
	Click(FVector2D(1000, 900), EKeys::LeftMouseButton);
	Click(BoxAt + FVector2D(20, 15), EKeys::LeftMouseButton);
	TestEqual(TEXT("A click elsewhere closed the menu"), Range.Count(TEXT("AmmoBox9mm")), 1);
	Click(BoxAt, EKeys::RightMouseButton);
	Click(BoxAt + FVector2D(20, 15), EKeys::LeftMouseButton);
	TestTrue(TEXT("The box became a sack of 20 in the same place"), Range.Count(TEXT("AmmoBox9mm")) == 0 && Range.Count(TEXT("Ammo9mm")) == 1
		&& Range.Get(Box).Item.Quantity == 20 && Range.Get(Box).PocketId == Bag);
	const FInventoryEntry Stored = Range.Get(Magazine);
	for (int32 Index = 0; Index < 3 && Panel->GetVisibleQuickPocket() != Stored.PocketId; ++Index) Panel->CycleQuickPocket();
	Click(InPocket + Stored.Position, EKeys::RightMouseButton);
	Click(InPocket + Stored.Position + FVector2D(20, 15), EKeys::LeftMouseButton);
	TestEqual(TEXT("Reload fills the magazine"), Range.Get(Magazine).Item.GetRounds(), 10);
	TestEqual(TEXT("Its rounds left the sack"), Range.Get(Box).Item.Quantity, 10);
	TestFalse(TEXT("A full magazine takes no more"), Use.RunMenuAction(Magazine));

	// Sacks join up to their limit and never mix.
	for (const FInventoryEntry& Entry : Inventory.GetEntries())
		if (Entry.PocketId == Pocket) { FItemInstance Removed; Inventory.RemoveItem(Entry.Item.InstanceId, Removed); }
	const FGuid Small = Range.Add(TEXT("Ammo9mm"), Pocket, 35), Other = Range.Add(TEXT("Ammo46mm"), Pocket, 5);
	FInventoryArrangement Merge; Merge.Kind = EInventoryArrangement::Merge; Merge.ItemId = Box; Merge.TargetId = Other;
	TestFalse(TEXT("Different rounds never mix"), Use.RequestArrangement(Merge));
	Merge.TargetId = Small;
	TestTrue(TEXT("The same rounds join"), Use.RequestArrangement(Merge));
	TestTrue(TEXT("Up to the sack's limit"), Range.Get(Small).Item.Quantity == 40 && Range.Get(Box).Item.Quantity == 5);
	TestEqual(TEXT("A sack never exceeds its limit"), Inventory.AddRounds(Small, Range.Get(Small).Item.Definition, 5), 0);
	Inventory.SetLoadedRounds(Magazine, 7);
	TestTrue(TEXT("Loading uses the smallest sack first"), Use.FillMagazine(Magazine) && Range.Get(Box).Item.Quantity == 2 && Range.Get(Small).Item.Quantity == 40);
	Use.CloseBackpack();
	Inventory.SetLoadedRounds(Magazine, 0);
	TestTrue(TEXT("With the backpack closed only the pockets count"), Use.FillMagazine(Magazine) && Range.Get(Box).Item.Quantity == 2 && Range.Get(Small).Item.Quantity == 30);

	// Dropping and picking up keeps the rounds together, and joins the sack in the pocket first.
	auto OnFloor = [&](FGuid Id) -> ADroppedItem*
	{
		for (TActorIterator<ADroppedItem> It(Range.World); It; ++It) if (IsValid(*It) && It->GetItem().InstanceId == Id) return *It;
		return nullptr;
	};
	if (!TestTrue(TEXT("Sack in hands"), Range.Take(Box))) return false;
	TestFalse(TEXT("Its model is in the hand"), FPlayerWeaponTestAccess::Parts(*Range.Weapon).IsEmpty());
	TestTrue(TEXT("Sack dropped"), Use.DropHeld());
	auto* Floor = OnFloor(Box);
	if (!TestTrue(TEXT("The floor sack keeps its rounds"), Floor && Floor->GetItem().Quantity == 2)) return false;
	TestEqual(TEXT("They fit in the pocket sack"), Floor->GiveRounds(&Inventory, Small), 2);
	TestTrue(TEXT("Nothing is left on the floor or duplicated"), !OnFloor(Box) && Range.Get(Small).Item.Quantity == 32);

	// A held box opened in the hands becomes a held sack.
	const FGuid Held = Range.Add(TEXT("AmmoBox556mm"), Bag);
	if (!TestTrue(TEXT("Box in hands"), Range.Take(Held))) return false;
	TestTrue(TEXT("Opened in the hands"), Use.RunMenuAction(Held));
	TestTrue(TEXT("The sack stays in the hands"), Use.GetHeldId() == Held && Range.Get(Held).Item.Quantity == 30 && Use.GetHeldName().Contains(TEXT("rounds")));
	const FGuid Rifle = Range.Add(TEXT("M4Magazine"), Pocket);
	TestTrue(TEXT("The held sack fills a magazine and is used up"), Use.FillMagazine(Rifle) && !Range.Get(Held).Item.IsValid() && !Use.HasHeldItem());

	// Older saves.
	FItemInstance Old = Range.Get(Range.Find(TEXT("Pistol"))).Item;
	Old.Magazine = nullptr; Old.MagazineId.Invalidate(); Old.LoadedRounds = 4;
	Old.UpdateFromOlderSave(false);
	TestTrue(TEXT("An old pistol gets a magazine with its rounds"), Old.Magazine && Old.MagazineId.IsValid() && Old.GetRounds() == 4 && Old.GetCapacity() == 10);
	Old.Magazine = nullptr; Old.LoadedRounds = INDEX_NONE;
	Old.UpdateFromOlderSave(false);
	TestEqual(TEXT("An old pistol that never fired is full"), Old.GetRounds(), 10);
	Old.Magazine = nullptr; Old.MagazineId.Invalidate(); Old.LoadedRounds = 0;
	Old.UpdateFromOlderSave(true);
	TestTrue(TEXT("A newer save keeps a gun without a magazine"), !Old.Magazine && Old.GetCapacity() == 0);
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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryStartWithGunsTest, "Prototype.Inventory.StartWithGuns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryStartWithGunsTest::RunTest(const FString&)
{
	FWeaponRange Range;
	if (!TestTrue(TEXT("Player ready"), Range.Player && Range.Use && Range.Use->Inventory)) return false;
	auto& Inventory = *Range.Use->Inventory;
	const FName Bag = TEXT("Backpack");
	auto Count = [&](const UItemDefinition* Definition) { int32 Result = 0; for (const auto& Entry : Inventory.GetEntries()) Result += Entry.Item.Definition == Definition; return Result; };
	TestFalse(TEXT("Checks never start with the testing guns"), AInventoryTestPile::StartsWithGuns());
	TestFalse(TEXT("The normal start has no MP7"), Range.Find(TEXT("MP7")).IsValid());
	const int32 Before = Inventory.GetEntries().Num();
	const FName Pockets[] = { UPlayerItemUseComponent::QuickPocketId(0), UPlayerItemUseComponent::QuickPocketId(1), UPlayerItemUseComponent::QuickPocketId(2) };
	TestTrue(TEXT("Everything fits"), AInventoryTestPile::GiveGuns(Inventory, Bag, Pockets));
	for (const FInventoryItemProfile& Profile : InventoryDemo::AmmoProfiles())
	{
		const UItemDefinition* Definition = Profile.Definition;
		const EAmmoRole Role = Definition->Ammo.Role;
		TestEqual(Definition->ItemId.ToString(), Count(Definition), Definition->IsGun() ? (Definition->ItemId == TEXT("M4") || Definition->ItemId == TEXT("PumpShotgun") ? 0 : 1) : Role == EAmmoRole::Magazine || Role == EAmmoRole::Box ? 2 : 0);
		if (Role != EAmmoRole::Magazine) continue;
		int32 Rounds = 0;
		for (const auto& Entry : Inventory.GetEntries()) if (Entry.Item.Definition == Definition)
		{
			Rounds += Entry.Item.GetRounds();
			TestTrue(Definition->ItemId.ToString() + TEXT(" is in a pocket"), UPlayerItemUseComponent::IsQuickPocket(Entry.PocketId));
		}
		TestEqual(Definition->ItemId.ToString() + TEXT(": one full, one empty"), Rounds, Definition->Ammo.Capacity);
	}
	const int32 After = Inventory.GetEntries().Num();
	TestEqual(TEXT("One gun, five magazines and seven boxes were added"), After - Before, 13);
	TestTrue(TEXT("Running it again adds nothing"), AInventoryTestPile::GiveGuns(Inventory, Bag, Pockets) && Inventory.GetEntries().Num() == After);

	// The M4 and the shotgun wait on the floor. One is taken into the hands, and taking the other leaves the first behind.
	TestEqual(TEXT("Two guns are on the floor"), AInventoryTestPile::DropLargeGuns(Range.Player), 2);
	TArray<ADroppedItem*> Guns;
	for (TActorIterator<ADroppedItem> It(Range.World); It; ++It) if (It->GetItem().Definition->IsGun()) Guns.Add(*It);
	if (!TestEqual(TEXT("Both can be found"), Guns.Num(), 2)) return false;
	auto OnFloor = [&](FGuid Id) { for (TActorIterator<ADroppedItem> It(Range.World); It; ++It) if (IsValid(*It) && It->GetItem().InstanceId == Id) return true; return false; };
	const FGuid First = Guns[0]->GetItem().InstanceId, Second = Guns[1]->GetItem().InstanceId;
	TestTrue(TEXT("First in hands"), Range.Use->PickUpToHands(Guns[0], false) && Range.Use->GetHeldId() == First);
	TestTrue(TEXT("Opening the backpack keeps it in the hands"), Range.Use->BeginOpenBackpack(false));
	Range.Use->Advance(1.f);
	TestTrue(TEXT("It has no place in the backpack"), Range.Use->GetHeldId() == First && !Range.Use->HasStowHome());
	FVector2D Space;
	TestFalse(TEXT("And no space can be found for it"), Inventory.FindSpace(First, Bag, Space));
	Range.Use->CloseBackpack();
	auto* Settings = GetMutableDefault<UInventoryInputSettings>();
	TGuardValue<bool> ReplaceSetting(Settings->bAllowItemReplace, false);
	TestTrue(TEXT("With item replacement off, the first stays in the hands"), !Range.Use->PickUpToHands(Guns[1], false) && Range.Use->GetHeldId() == First);
	Settings->bAllowItemReplace = true;
	TestTrue(TEXT("Second in hands"), Range.Use->PickUpToHands(Guns[1], false) && Range.Use->GetHeldId() == Second);
	TestTrue(TEXT("The first is back on the floor"), OnFloor(First) && !Range.Get(First).Item.IsValid());
	TestTrue(TEXT("The pistol replaces the second"), Range.Take(Range.Find(TEXT("Pistol"))) && OnFloor(Second) && !Range.Get(Second).Item.IsValid());
	return !HasAnyErrors();
}
#endif
