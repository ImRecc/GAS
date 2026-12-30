// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_Bot_ThrowGrenade.generated.h"

class ABotFlushGrenade;
class UAnimMontage;

/**
 * 反掩体驱赶手雷技能 (UGA_Bot_ThrowGrenade — D4-A)
 * @Purpose 仅使用单抛物线解算（无复杂墙面 bank-shot 反弹）将 ABotFlushGrenade 投至 LKP 掩体侧后方，
 *          并经 UCombatEventBusSubsystem 广播 BotBark_ThrowGrenade。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_ThrowGrenade : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_ThrowGrenade();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Setup")
	TSubclassOf<ABotFlushGrenade> GrenadeClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Timing", meta = (ClampMin = "0.08"))
	float WindupSeconds = 0.36f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Timing", meta = (ClampMin = "0.08"))
	float RecoverySeconds = 0.32f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Arc", meta = (ClampMin = "100.0"))
	float MinThrowDistCm = 360.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Arc", meta = (ClampMin = "500.0"))
	float MaxThrowDistCm = 2200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Arc", meta = (ClampMin = "0.0"))
	float FlankOffsetCm = 110.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Arc", meta = (ClampMin = "600.0"))
	float MaxLaunchSpeed = 2400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Damage", meta = (ClampMin = "100.0"))
	float ExplosionRadiusCm = 340.0f;

protected:
	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData
	) override;

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled
	) override;

private:
	bool TrySolveClearArc(AActor* Avatar, const FVector& SpawnLoc, const FVector& TargetLoc, FVector& OutVelocity) const;
	void OnWindupFinished();
	void OnRecoveryFinished();

	FVector CachedTargetLoc = FVector::ZeroVector;
	FVector CachedLaunchVel = FVector::ZeroVector;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> ActiveAbilityMontage;

	FTimerHandle WindupTimerHandle;
	FTimerHandle RecoveryTimerHandle;
	bool bGrenadeSpawned = false;
};
