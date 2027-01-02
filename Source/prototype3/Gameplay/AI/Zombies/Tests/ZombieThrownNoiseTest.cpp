#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Gameplay/AI/Zombies/ZombieCharacter.h"
#include "Gameplay/AI/Zombies/ZombieAIController.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Core/Characters/prototype3Character.h"
#include "GameFramework/PlayerController.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "Tests/AutomationEditorCommon.h"

/** Scrap metal thrown past a zombie's back draws it to where the piece landed, not to the player. */
class FZombieThrownNoiseScenario : public IAutomationLatentCommand
{
public:
	explicit FZombieThrownNoiseScenario(FAutomationTestBase* InTest) : Test(InTest), Started(FPlatformTime::Seconds()) {}
	bool Update() override
	{
		if (FPlatformTime::Seconds() - Started > 45) { Test->AddError(TEXT("The thrown item was never heard")); return true; }
		UWorld* World = GEditor ? GEditor->PlayWorld : nullptr;
		auto* Controller = World ? World->GetFirstPlayerController() : nullptr;
		auto* Player = Controller ? Cast<Aprototype3Character>(Controller->GetPawn()) : nullptr;
		auto* Use = Player && Player->HasActorBegunPlay() ? Player->FindComponentByClass<UPlayerItemUseComponent>() : nullptr;
		if (!Use || !Use->Inventory || World->GetTimeSeconds() < WaitUntil) return false;
		if (!Zombie.IsValid())
		{
			for (TActorIterator<AZombieCharacter> It(World); It; ++It) { if (It->GetController()) It->GetController()->Destroy(); It->Destroy(); }
			Player->SetActorLocation(FVector(-700, -1300, 96), false, nullptr, ETeleportType::TeleportPhysics);
			Controller->SetControlRotation(FRotator(10, 0, 0));
			Zombie = World->SpawnActor<AZombieCharacter>(FVector(0, -1300, 88), FRotator::ZeroRotator);
			WaitUntil = World->GetTimeSeconds() + 1.5;
			return !Test->TestNotNull(TEXT("Zombie"), Zombie.Get());
		}
		auto* AI = Cast<AZombieAIController>(Zombie->GetController());
		if (!Test->TestNotNull(TEXT("Zombie controller"), AI)) return true;
		if (!Scrap.IsValid())
		{
			Test->TestEqual(TEXT("The zombie is unaware before the throw"), Zombie->Suspicion, 0.f);
			FGuid Id;
			for (const FInventoryEntry& Entry : Use->Inventory->GetEntries()) if (Entry.Item.Definition->ItemId == TEXT("ScrapMetal")) Id = Entry.Item.InstanceId;
			Use->BeginOpenBackpack(false); Use->Advance(1.f);
			const bool bTaken = Use->EquipToHands(Id);
			Use->CloseBackpack();
			if (!Test->TestTrue(TEXT("Scrap thrown"), bTaken && Use->ThrowHeld())) return true;
			for (TActorIterator<ADroppedItem> It(World); It; ++It) if (It->GetItem().InstanceId == Id) Scrap = *It;
			return !Test->TestTrue(TEXT("Thrown piece exists"), Scrap.IsValid());
		}
		if (Zombie->Suspicion <= 0) return false;
		const FVector Clue = AI->GetLastKnownLocation();
		Test->TestTrue(TEXT("The clue is where the piece struck"), FVector::Dist2D(Clue, Scrap->GetActorLocation()) < 400);
		Test->TestTrue(TEXT("The clue is not the player"), FVector::Dist2D(Clue, Player->GetActorLocation()) > 500);
		Test->TestFalse(TEXT("Hearing it does not reveal the player"), AI->HasVisualContact() || AI->IsAlerted());
		return true;
	}
private:
	FAutomationTestBase* Test;
	double Started, WaitUntil = 0;
	TWeakObjectPtr<AZombieCharacter> Zombie;
	TWeakObjectPtr<ADroppedItem> Scrap;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZombieThrownNoiseTest, "Prototype.Zombies.ThrownNoise", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FZombieThrownNoiseTest::RunTest(const FString&)
{
	if (GEditor->PlayWorld) { AddError(TEXT("Run thrown noise test outside Play.")); return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/Zombies/Lvl_ZombieLab")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FZombieThrownNoiseScenario(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}
#endif
