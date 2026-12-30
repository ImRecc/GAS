// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_Bot_SniperPanicHipfire.generated.h"

class UAnimMontage;

/**
 * 狙击手 Wraith 墙角紧急腰射自卫技能 (UGA_Bot_SniperPanicHipfire)
 * 当玩家突进 < 500 cm 且后背无退路时立即熄灭镜面反光并快速连射 3 发自卫。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_SniperPanicHipfire : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_SniperPanicHipfire();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PanicHipfire|Projectile")
	TSubclassOf<AActor> ProjectileClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PanicHipfire|Timing", meta = (ClampMin = "0.05"))
	float WindupSeconds = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PanicHipfire|Timing", meta = (ClampMin = "1", ClampMax = "6"))
	int32 TotalShots = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PanicHipfire|Timing", meta = (ClampMin = "0.05"))
	float ShotIntervalSeconds = 0.14f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PanicHipfire|Timing", meta = (ClampMin = "0.05"))
	float RecoverySeconds = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PanicHipfire|Ballistics", meta = (ClampMin = "800.0"))
	float ProjectileSpeed = 3400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PanicHipfire|Ballistics", meta = (ClampMin = "0.0"))
	float SpreadHalfAngleDeg = 3.5f;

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
	void TickPanicShot();
	void OnRecoveryFinished();
	AActor* ResolveHostileTarget(AActor* Avatar) const;

	UPROPERTY()
	TWeakObjectPtr<AActor> LockedTarget;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> ActiveAbilityMontage;

	FTimerHandle WindupTimerHandle;
	FTimerHandle ShotTimerHandle;
	FTimerHandle RecoveryTimerHandle;

	int32 ShotsFired = 0;
};
