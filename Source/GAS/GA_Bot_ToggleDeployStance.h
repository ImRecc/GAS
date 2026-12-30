// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_Bot_ToggleDeployStance.generated.h"

class UAnimMontage;

/**
 * GRIM.exe 双态炮台切换技能 (UGA_Bot_ToggleDeployStance)
 * 在 State.Enemy.Stance.Mobile 与 State.Enemy.Stance.Deployed 之间切换：
 * - 架设 (0.60s): 停步锁死、挂 Deployed 标签（激活 28% 正面减伤与 Idle_Deploy/Deploy_AimOffset）；
 * - 撤架 (0.50s): 卸 Deployed、挂 Mobile、恢复移速；
 * - ForceUndeployIfDeployed: 硬直/打断/死亡时强制复原，绝不永久定身。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_ToggleDeployStance : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_ToggleDeployStance();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stance|Timing", meta = (ClampMin = "0.1"))
	float DeployDurationSeconds = 0.60f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stance|Timing", meta = (ClampMin = "0.1"))
	float UndeployDurationSeconds = 0.50f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stance|Movement", meta = (ClampMin = "100.0"))
	float MobileWalkSpeed = 480.0f;

	UFUNCTION(BlueprintCallable, Category = "GAS|Enemy|Stance")
	static void ForceUndeployIfDeployed(AActor* BotActor, float RestoreWalkSpeed = 480.0f);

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
	void OnTransitionFinished();
	UAnimMontage* PlayStanceTransitionAnim(AActor* Avatar, bool bEnteringDeployed);

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> ActiveTransitionMontage;

	bool bPendingUndeployUnlock = false;
	FTimerHandle TransitionTimerHandle;
};
