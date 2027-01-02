#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Gameplay/Player/Inventory/InventoryTypes.h"
#include "Gameplay/Shelter/Build/ShelterBuildModel.h"
#include "ZoneSave.generated.h"

class UShelterPieceDefinition;

USTRUCT()
struct FBasePieceRecord
{
	GENERATED_BODY()
	UPROPERTY() FShelterPlacement Placement;
	UPROPERTY() TSoftObjectPtr<UShelterPieceDefinition> Definition;
	UPROPERTY() FName ChestPocket;
	UPROPERTY() FGuid StockId;
	UPROPERTY() bool bSwitchedOn = false;
};

USTRUCT()
struct FBaseDropRecord
{
	GENERATED_BODY()
	UPROPERTY() FItemInstance Item;
	UPROPERTY() FName Profile;
	UPROPERTY() FTransform Transform;
};

/** Each slot owns one player and one shelter. Chest pockets share the inventory's item identities. */
UCLASS()
class UZoneSave : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Version = 0;
	UPROPERTY() TArray<FInventoryPocket> Pockets;
	UPROPERTY() TArray<FInventoryEntry> Entries;
	UPROPERTY() FItemInstance Backpack;
	UPROPERTY() FGuid Held;
	UPROPERTY() bool bEquipped = true;
	UPROPERTY() bool bLightOn = false;
	UPROPERTY() float Health = 0;
	UPROPERTY() float Stamina = 0;
	UPROPERTY() bool bExhausted = false;
	/** Absent from older saves, which reads as no effect. */
	UPROPERTY() float StaminaEaseSeconds = 0;
	UPROPERTY() TArray<FBasePieceRecord> Pieces;
	UPROPERTY() TArray<FBaseDropRecord> Drops;
	UPROPERTY() bool bDoorOpen = false;
	UPROPERTY() bool bLampLit = false;
	/** False in saves made before guns had magazines. Their guns receive one when loaded. */
	UPROPERTY() bool bMagazines = false;
};
