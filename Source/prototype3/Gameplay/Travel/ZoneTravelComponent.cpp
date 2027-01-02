#include "Gameplay/Travel/ZoneTravelComponent.h"
#include "Gameplay/Travel/ZoneSave.h"
#include "Core/PlayerControllers/prototype3PlayerController.h"
#include "Core/Characters/prototype3Character.h"
#include "Gameplay/Combat/Melee/PlayerMeleeComponent.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/InventoryTestPile.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Gameplay/Player/Vitals/PlayerVitalsComponent.h"
#include "Gameplay/Shelter/Build/ShelterBuildArea.h"
#include "Gameplay/Procedural/Encounter/HouseEncounter.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "Gameplay/Procedural/HouseGenerationPreset.h"
#include "Gameplay/Shelter/Build/ShelterBuildComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

namespace
{
constexpr const TCHAR* DestinationNames[] = { TEXT("Small office"), TEXT("Compact house"), TEXT("Family house") };
constexpr int32 TemporarySlot = 3;
constexpr int32 Base = -1;
constexpr int32 Stay = -2;
constexpr double SiteDistance = 12000;
}

FString UZoneTravelComponent::SlotName(int32 Index) const
{
	return FString::Printf(TEXT("%s_%d"), *SlotPrefix, Index + 1);
}

// A second file covers interruption between moving the old save and promoting the staged one.
FString UZoneTravelComponent::LastGoodSlot(int32 Index) const
{
	return SlotName(Index) + TEXT("_previous");
}

FString UZoneTravelComponent::ReadableSlot(int32 Index) const
{
	return UGameplayStatics::DoesSaveGameExist(SlotName(Index), 0) ? SlotName(Index) : LastGoodSlot(Index);
}

UZoneTravelComponent::UZoneTravelComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UZoneTravelComponent::BeginPlay()
{
	Super::BeginPlay();
	PC = CastChecked<Aprototype3PlayerController>(GetOwner());
	FWorldDelegates::OnWorldBeginTearDown.AddUObject(this, &UZoneTravelComponent::OnTearDown);
}

void UZoneTravelComponent::OnTearDown(UWorld* World)
{
	if (World == GetWorld()) SaveOnExit();
}

void UZoneTravelComponent::SaveOnExit()
{
	// A later signal may find the base half destroyed, so it must not replace the save made by the first.
	if (bExitHandled) return;
	bExitHandled = true;
	if (Slot == INDEX_NONE || Slot == TemporarySlot) return;
	// Death is never written. Continuing returns to the last save made alive.
	if (IsValid(Vitals) && !Vitals->IsAlive()) return;
	if (!Save()) UE_LOG(LogTemp, Error, TEXT("Unable to save shelter slot %d during shutdown"), Slot+1);
}

void UZoneTravelComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	FWorldDelegates::OnWorldBeginTearDown.RemoveAll(this);
	if (bAtMenu && PC) CloseMenu();
	Super::EndPlay(Reason);
}

void UZoneTravelComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	auto* Character = PC->GetCharacter();
	if (!Character || !Character->HasActorBegunPlay() || !GetWorld()->GetGameViewport()) return;
	if (!bInitialized)
	{
		Area = Cast<AShelterBuildArea>(UGameplayStatics::GetActorOfClass(this, AShelterBuildArea::StaticClass()));
		Inventory = Character->FindComponentByClass<UInventoryComponent>();
		Use = Character->FindComponentByClass<UPlayerItemUseComponent>();
		Vitals = Character->FindComponentByClass<UPlayerVitalsComponent>();
		if (!Area || !Inventory || !Use || !Vitals || !Use->Inventory) return;
		BaseSpawn = Character->GetActorTransform();
		if (auto* Start = UGameplayStatics::GetActorOfClass(this, APlayerStart::StaticClass()))
			BaseSpawn = Start->GetActorTransform();
		bInitialized = true;
		ShowSlots();
		return;
	}
	if (Slot == INDEX_NONE) return;
	if (PendingZone)
	{
		FinishGeneration();
		return;
	}
	if (bAtMenu || ActiveZone || !Vitals->IsAlive()) return;
	// Keep a capsule of floor past the crossing. The build grid is smaller than the authored floor.
	const FVector Local = Area->GetActorTransform().InverseTransformPosition(Character->GetActorLocation());
	if (Local.Z > 0 && Local.Z < 500 && (Local.X < -230 || Local.X > 1430 || Local.Y < -490 || Local.Y > 1350))
		ShowDestinations();
}

void UZoneTravelComponent::Menu(const FString& Title, const TArray<TPair<FString,TFunction<void()>>>& Buttons, const FString& Error)
{
	auto* Viewport = GetWorld()->GetGameViewport();
	if (!Viewport) return;
	if (bAtMenu) PC->CloseHouseExitChoice();
	else
	{
		PC->ClosePauseMenu();
		PC->CloseInventoryDemo();
		if (auto* Build = PC->GetBuildComponent()) Build->Close();
		Use->CloseBackpack();
		Use->CancelUse();
		Use->CancelQuickItemHold();
		if (auto* Melee = PC->GetPawn()->FindComponentByClass<UPlayerMeleeComponent>()) Melee->StopAttacking();
		PC->GetCharacter()->GetCharacterMovement()->StopMovementImmediately();
		PC->SetPause(true);
		bAtMenu = true;
	}
	PC->bCursorBeforeHouseExit = PC->bShowMouseCursor;
	PC->SetIgnoreMoveInput(true);
	PC->SetIgnoreLookInput(true);
	PC->bShowMouseCursor = true;
	PC->FlushPressedKeys();

	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	List->AddSlot().AutoHeight().Padding(6,4,6,16)[SNew(STextBlock)
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 19)).Text(FText::FromString(Title))];
	if (!Error.IsEmpty())
		List->AddSlot().AutoHeight().Padding(6)[SNew(STextBlock).WrapTextAt(370)
			.ColorAndOpacity(FLinearColor(1,.55f,.32f)).Text(FText::FromString(Error))];
	TSharedPtr<SButton> Focus;
	for (const auto& Option : Buttons)
	{
		auto Button = SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(14,10))
			.Text(FText::FromString(Option.Key))
			.OnClicked_Lambda([Action = Option.Value]() { Action(); return FReply::Handled(); });
		if (!Focus) Focus = Button;
		List->AddSlot().AutoHeight().Padding(5)[Button];
	}
	PC->HouseExitMenu = SNew(SOverlay) + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[SNew(SBorder).Padding(24).BorderBackgroundColor(FLinearColor(.045f,.055f,.06f,.98f))
		[SNew(SBox).WidthOverride(400)[List]]];
	Viewport->AddViewportWidgetContent(PC->HouseExitMenu.ToSharedRef(), 210);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Focus);
	PC->SetInputMode(Mode);
}

void UZoneTravelComponent::CloseMenu()
{
	if (!bAtMenu) return;
	bAtMenu = false;
	PC->CloseHouseExitChoice();
	PC->SetPause(false);
}

void UZoneTravelComponent::ShowSlots(int32 Confirm, FString Error)
{
	TArray<TPair<FString,TFunction<void()>>> Buttons;
	if (Confirm != INDEX_NONE)
	{
		Buttons.Emplace(TEXT("Cancel"), [this] { ShowSlots(); });
		Buttons.Emplace(TEXT("Replace with new game"), [this, Confirm] { OpenSlot(Confirm, false); });
		Menu(FString::Printf(TEXT("Replace slot %d?"), Confirm+1), Buttons, TEXT("This will erase the saved player and base."));
		return;
	}
	for (int32 Index=0; Index<TemporarySlot; ++Index)
	{
		const bool bExists = UGameplayStatics::DoesSaveGameExist(ReadableSlot(Index), 0);
		Buttons.Emplace(FString::Printf(TEXT("Slot %d    /    %s"), Index+1, bExists ? TEXT("Continue") : TEXT("New game")),
			[this, Index, bExists] { OpenSlot(Index, bExists); });
		if (bExists)
			Buttons.Emplace(FString::Printf(TEXT("Replace slot %d..."), Index+1), [this, Index] { ShowSlots(Index); });
	}
	Buttons.Emplace(TEXT("Temporary    /    Clears on exit"), [this] { OpenSlot(TemporarySlot, false); });
	Menu(TEXT("Choose a save slot"), Buttons, Error);
}

void UZoneTravelComponent::OpenSlot(int32 Index, bool bLoad)
{
	if (bLoad)
	{
		auto* Data = Cast<UZoneSave>(UGameplayStatics::LoadGameFromSlot(ReadableSlot(Index), 0));
		if (!Data || !Restore(*Data))
		{
			ShowSlots(INDEX_NONE, TEXT("Unable to restore this save. Choose another slot or try again."));
			return;
		}
	}
	Slot = Index;
	if (!bLoad && !Save())
	{
		Slot = INDEX_NONE;
		ShowSlots(INDEX_NONE, TEXT("Could not create the save. Check available disk space."));
		return;
	}
	if (!bLoad && AInventoryTestPile::StartsWithGuns()) AInventoryTestPile::DropLargeGuns(PC->GetPawn());
	CloseMenu();
}

bool UZoneTravelComponent::Save()
{
	if (Slot == INDEX_NONE || !IsValid(Vitals) || !Vitals->IsAlive()) return false;
	UZoneSave* Data = Capture();
	if (!Data) return false;
	if (Slot == TemporarySlot)
	{
		Temporary = Data;
		return true;
	}
	// Stage the new data next to the current slot. A failed serialization or write leaves the previous file intact.
	TArray<uint8> Bytes;
	if (!UGameplayStatics::SaveGameToMemory(Data, Bytes)) return false;
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("SaveGames");
	const FString Path = Folder / (SlotName(Slot) + TEXT(".sav"));
	const FString Staging = Path + TEXT(".pending");
	auto& Files = IFileManager::Get();
	if (!Files.MakeDirectory(*Folder, true) || !FFileHelper::SaveArrayToFile(Bytes, *Staging)) return false;
	const FString Previous = Folder / (LastGoodSlot(Slot) + TEXT(".sav"));
	if (Files.FileExists(*Path) && !Files.Move(*Previous, *Path, true, false, false, true)) return false;
	if (!Files.Move(*Path, *Staging, false, false, false, true))
	{
		if (Files.FileExists(*Previous)) Files.Move(*Path, *Previous, false, false, false, true);
		return false;
	}
	Files.Delete(*Previous, false, false, true);
	return true;
}

void UZoneTravelComponent::ShowDestinations(const FString& Error)
{
	if (PendingZone || Slot == INDEX_NONE) return;
	if (Choices.IsEmpty())
	{
		const int32 Home = FMath::RandRange(1, 2);
		Choices = {0, Home};
		if (FMath::RandBool()) Choices.Swap(0, 1);
	}
	TArray<TPair<FString,TFunction<void()>>> Buttons;
	Buttons.Emplace(TEXT("Base"), [this] { Travel(Base); });
	for (int32 Index : Choices)
		Buttons.Emplace(DestinationNames[Index], [this, Index] { Travel(Index); });
	Buttons.Emplace(TEXT("Stay here"), [this] { Travel(Stay); });
	Menu(TEXT("Where do you want to go?"), Buttons, Error);
}

void UZoneTravelComponent::Travel(int32 Destination)
{
	auto* Player = PC->GetCharacter();
	if (!bAtMenu || !Player || PendingZone) return;
	if (Destination != Stay && !Vitals->IsAlive())
		return ShowDestinations(TEXT("You died. Close the game and start again to continue from your last save."));
	if (Destination != Stay && !Save())
	{
		ShowDestinations(TEXT("Save failed. Your current zone is still available."));
		return;
	}
	if (Destination < 0)
	{
		if (Destination == Stay && ActiveZone)
		{
			if (!ActiveZone->ReturnToSpawn()) return ShowDestinations(TEXT("The entrance is blocked. Try another destination."));
		}
		else
		{
			if (!Player->TeleportTo(BaseSpawn.GetLocation(), BaseSpawn.Rotator(), false, false))
				return ShowDestinations(TEXT("The base entrance is blocked."));
			Player->GetCharacterMovement()->StopMovementImmediately();
			PC->SetControlRotation(BaseSpawn.Rotator());
			DiscardVisit();
		}
		Choices.Reset();
		CloseMenu();
		return;
	}

	// Alternate sites so the last playable layout remains intact through navigation and spawn checks.
	const FVector Origin(bSecondSite ? -SiteDistance : SiteDistance, 0, 0);
	PendingZone = GetWorld()->SpawnActor<AHouseEncounter>(Origin, FRotator::ZeroRotator);
	if (!PendingZone) return ShowDestinations(TEXT("Could not start the trip."));
	PendingZone->Preset = HousePresetDefaults::LoadOrDefault(Destination);
	PendingZone->HouseSettings.Seed = static_cast<int32>(FGuid::NewGuid().A);
	Menu(TEXT("Preparing destination..."), {}, FString());
	// Navigation needs world ticks. Suppress attacks from the previous encounter while the player has no input.
	if (auto* Survivor = Cast<Aprototype3Character>(Player))
	{
		bWasInvisible = Survivor->IsDebugInvisibleToZombies();
		Survivor->SetDebugInvisibleToZombies(true);
	}
	PC->SetPause(false);
	PendingZone->Prepare(Player);
}

void UZoneTravelComponent::FinishGeneration()
{
	if (PendingZone->State == EHouseEncounterState::Preparing) return;
	if (auto* Survivor = Cast<Aprototype3Character>(PC->GetPawn()))
		Survivor->SetDebugInvisibleToZombies(bWasInvisible);
	if (PendingZone->State != EHouseEncounterState::Active)
	{
		const FString Error = PendingZone->LastError;
		PendingZone->Destroy();
		PendingZone = nullptr;
		ShowDestinations(Error);
		PC->SetPause(true);
		return;
	}
	DiscardVisit();
	ActiveZone = PendingZone;
	PendingZone = nullptr;
	bSecondSite = !bSecondSite;
	Choices.Reset();
	CloseMenu();
}

void UZoneTravelComponent::DiscardVisit()
{
	if (!ActiveZone) return;
	// Player drops are independent of the encounter's original loot list.
	for (TActorIterator<ADroppedItem> It(GetWorld()); It; ++It)
		if (FMath::Abs(It->GetActorLocation().X - ActiveZone->GetActorLocation().X) < SiteDistance*.5)
			It->Destroy();
	ActiveZone->Destroy();
	ActiveZone = nullptr;
}
