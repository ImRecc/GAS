// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_Bot_EliteCloseBuckshot.generated.h"

class UAnimMontage;

/**
 * 精英先锋 Murdock 近距震荡散喷技能 (UGA_Bot_EliteCloseBuckshot)
 * 正面 0–320 cm / 0–110° 贴脸压制反制，带击退与单目标封顶伤害。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_EliteCloseBuckshot : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_EliteCloseBuckshot();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Timing", meta = (ClampMin = "0.05"))
	float WindupSeconds = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Timing", meta = (ClampMin = "0.05"))
	float RecoverySeconds = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Ballistics", meta = (ClampMin = "1", ClampMax = "24"))
	int32 PelletCount = 7;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Ballistics", meta = (ClampMin = "1.0", ClampMax = "45.0"))
	float SpreadConeHalfAngleDeg = 16.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Ballistics", meta = (ClampMin = "100.0"))
	float EffectiveRangeCm = 420.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Damage", meta = (ClampMin = "0.5"))
	float DamagePerPellet = 4.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Damage", meta = (ClampMin = "1.0"))
	float MaxDamagePerTarget = 24.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Knockback", meta = (ClampMin = "0.0"))
	float KnockbackHorizontalSpeed = 950.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Buckshot|Knockback", meta = (ClampMin = "0.0"))
	float KnockbackUpZ = 220.0f;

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
	void OnWindupFinished();
	void OnRecoveryFinished();
	AActor* ResolveHostileTarget(AActor* Avatar) const;

	UPROPERTY()
	TWeakObjectPtr<AActor> LockedTarget;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> ActiveAbilityMontage;

	FTimerHandle WindupTimerHandle;
	FTimerHandle RecoveryTimerHandle;
};
