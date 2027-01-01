#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ZoneTravelComponent.generated.h"

class Aprototype3PlayerController;
class AShelterBuildArea;
class AHouseEncounter;
class UZoneSave;
class UInventoryComponent;
class UPlayerItemUseComponent;
class UPlayerVitalsComponent;

/** Local shelter session. Stage a fresh encounter away from the current zone until it activates. */
UCLASS()
class UZoneTravelComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UZoneTravelComponent();
	void ShowDestinations(const FString& Error = FString());
	/** Saves a permanent slot once, from whichever shutdown signal arrives first. */
	void SaveOnExit();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
private:
	UPROPERTY() TObjectPtr<Aprototype3PlayerController> PC;
	UPROPERTY() TObjectPtr<AShelterBuildArea> Area;
	UPROPERTY() TObjectPtr<AHouseEncounter> ActiveZone;
	UPROPERTY() TObjectPtr<AHouseEncounter> PendingZone;
	UPROPERTY() TObjectPtr<UInventoryComponent> Inventory;
	UPROPERTY() TObjectPtr<UPlayerItemUseComponent> Use;
	UPROPERTY() TObjectPtr<UPlayerVitalsComponent> Vitals;
	UPROPERTY() TObjectPtr<UZoneSave> Temporary;
	FTransform BaseSpawn;
	int32 Slot = INDEX_NONE;
	bool bInitialized = false;
	bool bAtMenu = false;
	bool bSecondSite = false;
	bool bWasInvisible = false;
	bool bExitHandled = false;
	TArray<int32> Choices;
	/** Checks use their own file names so they can never touch the player's slots. */
	FString SlotPrefix = TEXT("Shelter");
	friend struct FZoneTravelTestAccess;
	FString SlotName(int32 Index) const;
	FString LastGoodSlot(int32 Index) const;
	FString ReadableSlot(int32 Index) const;
	void ShowSlots(int32 Confirm = INDEX_NONE, FString Error = FString());
	void OpenSlot(int32 Index, bool bLoad);
	void Menu(const FString& Title, const TArray<TPair<FString,TFunction<void()>>>& Buttons, const FString& Error);
	void CloseMenu();
	void Travel(int32 Destination);
	void DiscardVisit();
	void FinishGeneration();
	void OnTearDown(UWorld* World);
	UZoneSave* Capture();
	bool Restore(const UZoneSave& Data);
	bool Save();
};
