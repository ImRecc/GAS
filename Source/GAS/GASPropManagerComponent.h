// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "GASPropManagerComponent.generated.h"

/**
 * Single ammo pool runtime & config record for a GameplayTag ammo type.
 */
USTRUCT(BlueprintType)
struct GAS_API FGASAmmoPool
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (ClampMin = "0"))
	int32 CurrentAmmo = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo", meta = (ClampMin = "0"))
	int32 MaxAmmo = 0;
};

/**
 * Equipment & centralized ammo pool base component inherited by BPAC_propManager.
 */
UCLASS(Blueprintable, BlueprintType, ClassGroup = (Equipment), meta = (BlueprintSpawnableComponent))
class GAS_API UGASPropManagerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Default starting & maximum ammo capacities configured per Ammo.* GameplayTag. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ammo")
	TMap<FGameplayTag, FGASAmmoPool> DefaultAmmoPools;

	/** Runtime ammo pools keyed by Ammo.* GameplayTag. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ammo")
	TMap<FGameplayTag, FGASAmmoPool> AmmoInventory;

	/** Initializes AmmoInventory from DefaultAmmoPools with clamped capacities. */
	UFUNCTION(BlueprintCallable, Category = "Ammo")
	void F_InitAmmoInventory();

	/** Reads current and max ammo for the specified AmmoTag; returns false if not registered. */
	UFUNCTION(BlueprintPure, Category = "Ammo")
	bool F_GetAmmoPool(FGameplayTag AmmoTag, int32& OutCurrentAmmo, int32& OutMaxAmmo) const;

	/** Checks whether the specified ammo pool can afford Cost (or weapon is infinite / cost <= 0). */
	UFUNCTION(BlueprintPure, Category = "Ammo")
	bool F_HasEnoughAmmo(FGameplayTag AmmoTag, int32 Cost, bool bInfiniteAmmo = false) const;

	/** Atomically validates and deducts Cost from AmmoInventory, notifying HUD on success. */
	UFUNCTION(BlueprintCallable, Category = "Ammo")
	bool F_TryConsumeAmmo(FGameplayTag AmmoTag, int32 Cost, bool bInfiniteAmmo = false);

	/**
	 * Adds ammo to a specific AmmoTag, the active weapon's pool (if AmmoTag invalid), or all pools (if bRefillAll).
	 * Returns false without consuming the pickup if target pools are already full or inapplicable.
	 */
	UFUNCTION(BlueprintCallable, Category = "Ammo")
	bool F_TryAddAmmo(FGameplayTag AmmoTag, float RefillPercent = 0.25f, int32 FlatAmount = 0, bool bRefillAll = false);

	/** Pushes the currently equipped weapon's ammo state to BPI_playerUI::IF_UpdateAmmo. */
	UFUNCTION(BlueprintImplementableEvent, BlueprintCallable, Category = "Ammo")
	void F_NotifyAmmoUI();

	/** Implemented in Blueprint (BPAC_propManager) to report active weapon AmmoTypeTag and bInfiniteAmmo. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Ammo")
	void K2_GetActiveWeaponAmmoInfo(FGameplayTag& OutAmmoTag, bool& bOutInfiniteAmmo);
};
