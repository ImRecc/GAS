// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_Bot_DroneHarasserFire.generated.h"

/**
 * 骚扰无人机独立高速轻点射技能 (UGA_Bot_DroneHarasserFire)
 *
 * 与 Murdock 的 GA_Bot_EliteBurstPlasma 完全解耦：
 * 0.22s 短预警 → 3–4 连发高速轻点射（0.11s 间隔、3600 cm/s、带 DroneFire + 无阴影枪口闪光 + 机身反冲）→ 0.45s 收势。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_DroneHarasserFire : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_DroneHarasserFire();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Projectile")
	TSubclassOf<AActor> ProjectileClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Timing", meta = (ClampMin = "1"))
	int32 MinBurstRounds = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Timing", meta = (ClampMin = "1"))
	int32 MaxBurstRounds = 4;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Timing", meta = (ClampMin = "0.05"))
	float TelegraphSeconds = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Timing", meta = (ClampMin = "0.05"))
	float ShotIntervalSeconds = 0.11f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Timing", meta = (ClampMin = "0.05"))
	float RecoverySeconds = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Ballistics", meta = (ClampMin = "500.0"))
	float ProjectileSpeed = 3600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Ballistics", meta = (ClampMin = "0.0"))
	float SpreadHalfAngleDeg = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Ballistics", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LeadFactor = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DroneFire|Feedback", meta = (ClampMin = "0.0"))
	float RecoilKickStrength = 200.0f;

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
	AActor* ResolveHostileTarget(AActor* Avatar) const;
	void OnTelegraphFinished();
	void FireSingleRound();
	void OnRecoveryFinished();

	UPROPERTY()
	TWeakObjectPtr<AActor> LockedTarget;

	FTimerHandle TelegraphTimerHandle;
	FTimerHandle BurstTimerHandle;
	FTimerHandle RecoveryTimerHandle;

	int32 TotalRounds = 3;
	int32 RoundsFired = 0;
};
