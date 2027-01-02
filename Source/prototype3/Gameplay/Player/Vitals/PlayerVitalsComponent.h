#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PlayerVitalsComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPlayerVitalValueChangedDelegate,
	float, CurrentValue, float, MaxValue, float, Percentage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPlayerDiedDelegate);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPlayerDamageAppliedDelegate, float, Amount, bool, bInterruptActions);

/** Owns the player's health and stamina state. Movement policy stays on the character. */
UCLASS(ClassGroup=(Player), meta=(BlueprintSpawnableComponent))
class PROTOTYPE3_API UPlayerVitalsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPlayerVitalsComponent();

	/** Initializes resources from the character's Blueprint-compatible configuration. */
	void InitializeVitals(float InMaxHealth, float InMaxStamina,
		float InStaminaRecoveryPerSecond, float InExhaustionRecoveryFraction);

	/** Applies damage without allowing health to fall below zero. */
	UFUNCTION(BlueprintCallable, Category="Player|Vitals")
	float ApplyDamage(float Amount, bool bInterruptActions = true);

	/** Restores health without reviving a dead owner. Returns the amount restored. */
	UFUNCTION(BlueprintCallable, Category="Player|Vitals")
	float Heal(float Amount);

	/** Pays an action cost atomically and optionally postpones stamina recovery. */
	UFUNCTION(BlueprintCallable, Category="Player|Vitals")
	bool TryConsumeStamina(float Amount, float RecoveryDelay = 0.0f);

	/** Drains a continuous stamina amount. Reaching zero enables the exhaustion lock. */
	bool DrainStamina(float Amount);

	/** Refills stamina, ends exhaustion, and makes running and sprinting cost less for a while. */
	void RefreshStamina(float EaseSeconds);

	/** Seconds left of the cheaper running and sprinting. */
	float GetStaminaEaseSeconds() const;

	/** Recovers stamina for this frame, respecting the delay and exhaustion threshold. */
	bool RecoverStamina(float DeltaSeconds, float RecoveryMultiplier = 1.0f);

	UFUNCTION(BlueprintPure, Category="Player|Vitals")
	bool IsAlive() const { return CurrentHealth > 0.0f; }

	UFUNCTION(BlueprintPure, Category="Player|Vitals")
	bool IsStaminaExhausted() const { return bStaminaExhausted; }

	UFUNCTION(BlueprintPure, Category="Player|Vitals")
	float GetHealthPercent() const;

	UFUNCTION(BlueprintPure, Category="Player|Vitals")
	float GetStaminaPercent() const;

	UFUNCTION(BlueprintPure, Category="Player|Vitals")
	float GetCurrentHealth() const { return CurrentHealth; }

	UFUNCTION(BlueprintPure, Category="Player|Vitals")
	float GetMaxHealth() const { return MaxHealth; }

	UFUNCTION(BlueprintPure, Category="Player|Vitals")
	float GetCurrentStamina() const { return CurrentStamina; }

	UFUNCTION(BlueprintPure, Category="Player|Vitals")
	float GetMaxStamina() const { return MaxStamina; }

	UPROPERTY(BlueprintAssignable, Category="Player|Vitals")
	FPlayerVitalValueChangedDelegate OnHealthChanged;

	/** Future bleeding/poison ticks can opt out of interrupting inventory and healing. Death still closes both. */
	UPROPERTY(BlueprintAssignable, Category="Player|Vitals")
	FPlayerDamageAppliedDelegate OnDamageApplied;

	UPROPERTY(BlueprintAssignable, Category="Player|Vitals")
	FPlayerVitalValueChangedDelegate OnStaminaChanged;

	UPROPERTY(BlueprintAssignable, Category="Player|Vitals")
	FPlayerDiedDelegate OnDeath;

	void RestoreVitals(float Health, float Stamina, bool bExhausted, float EaseSeconds = 0.f)
	{
		SetStaminaEase(EaseSeconds);
		CurrentHealth = FMath::Clamp(Health, 0.f, MaxHealth);
		CurrentStamina = FMath::Clamp(Stamina, 0.f, MaxStamina);
		bStaminaExhausted = bExhausted;
		BroadcastHealthChanged();
		BroadcastStaminaChanged();
	}

private:
	void BroadcastHealthChanged();
	void BroadcastStaminaChanged();
	void SetStaminaEase(float Seconds);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Player|Vitals", meta=(AllowPrivateAccess="true"))
	float MaxHealth = 100.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Player|Vitals", meta=(AllowPrivateAccess="true"))
	float CurrentHealth = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Player|Vitals", meta=(AllowPrivateAccess="true"))
	float MaxStamina = 100.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Player|Vitals", meta=(AllowPrivateAccess="true"))
	float CurrentStamina = 0.0f;

	float StaminaRecoveryPerSecond = 50.0f;
	float ExhaustionRecoveryFraction = 0.25f;
	double StaminaRecoveryResumeTime = 0.0;
	/** World time, so it stands still while the game is paused. */
	double StaminaEaseEndTime = 0.0;
	bool bStaminaExhausted = false;
};
