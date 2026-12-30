// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_Bot_SummonDrone.generated.h"

class APawn;
class UAnimMontage;

/**
 * 精英/重炮母体召唤袭扰无人机技能 (UGA_Bot_SummonDrone — D5-A)
 * @Purpose 每母体 <=2、全场 <=4，不注册进 BP_EncounterManager::TrackedEnemies，
 *          清空召唤物 LootDrops 防止无限刷掉落，并在母体死亡时联动立即自爆。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_SummonDrone : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_SummonDrone();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Summon|Setup")
	TSoftClassPtr<APawn> DroneClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Summon|Timing", meta = (ClampMin = "0.1"))
	float WindupSeconds = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Summon|Timing", meta = (ClampMin = "0.1"))
	float RecoverySeconds = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Summon|Limits", meta = (ClampMin = "1", ClampMax = "4"))
	int32 MaxPerMother = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Summon|Limits", meta = (ClampMin = "1", ClampMax = "6"))
	int32 MaxGlobal = 4;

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
	FVector ComputeClearSpawnLocation(AActor* MotherAvatar) const;
	void OnWindupFinished();
	void OnRecoveryFinished();

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> ActiveAbilityMontage;

	FTimerHandle WindupTimerHandle;
	FTimerHandle RecoveryTimerHandle;
};
