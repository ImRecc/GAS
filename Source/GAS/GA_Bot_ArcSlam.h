// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayTagContainer.h"
#include "GA_Bot_ArcSlam.generated.h"

class UAnimMontage;

/**
 * 精英怪 3D 抛物线跨层跳砸技能 (UGA_Bot_ArcSlam)
 *
 * 解决旧版 GA_Bot_EliteDashSlam 只能平地冲刺、遇到高台/矮管道就罚站的问题：
 * 1. 前摇蓄力预警（橙红调试球），锁定敌对目标；
 * 2. 结合 2D 速度提前量 + 向下地面贴合探测（防跳出天台外掉空），解算 3D 抛物线直接跃上高台或跨越断口；
 * 3. 落地（或滞空上限到达）瞬间调用 CFLF_SphereDamageHostiles 造成范围砸击伤害；
 * 4. 半血以下且近身时自动衔接二段上挑（Ability.Enemy.Attack.EliteFollowupUppercut），否则短暂后摇结束。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_ArcSlam : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_ArcSlam();

	/** 起跳前摇预警时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Timing", meta = (ClampMin = "0.05"))
	float WindupSeconds = 0.35f;

	/** 抛物线弧顶至少高出起/终点较大值的净空裕量（cm，越大抛物线越高挑越不易撞檐口） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Ballistic", meta = (ClampMin = "60.0"))
	float MinArcClearanceCm = 175.0f;

	/** 最大起跳合速度上限（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Ballistic", meta = (ClampMin = "800.0"))
	float MaxLaunchSpeed = 2600.0f;

	/** 对目标水平移动速度的提前量预判时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Ballistic", meta = (ClampMin = "0.0"))
	float LeadPredictionSeconds = 0.12f;

	/** 落地砸击范围半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Damage", meta = (ClampMin = "50.0"))
	float SlamRadius = 260.0f;

	/** 落地砸击伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Damage", meta = (ClampMin = "1.0"))
	float SlamDamage = 35.0f;

	/** 未触发变招时的落地破绽后摇时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Timing", meta = (ClampMin = "0.05"))
	float RecoverySeconds = 0.40f;

	/** 半血以下触发连招上挑的血量阈值 (0~1) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Followup", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FollowupHealthThreshold = 0.50f;

	/** 落地后距离目标多少厘米以内才接二段上挑 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Followup", meta = (ClampMin = "50.0"))
	float FollowupMaxDistance2D = 320.0f;

	/** 衔接的二段技能标签 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Followup")
	FGameplayTag FollowupAbilityTag;

	/** 是否绘制前摇、抛物线与砸地调试范围球 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arc Slam|Debug")
	bool bDrawDebug = false;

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
	void TickImpactCheck();
	void OnSlamImpact();
	void OnRecoveryFinished();
	AActor* ResolveHostileTarget(AActor* Avatar) const;

	UPROPERTY()
	TWeakObjectPtr<AActor> LockedTarget;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> ActiveAbilityMontage;

	FTimerHandle WindupTimerHandle;
	FTimerHandle ImpactCheckTimerHandle;
	FTimerHandle RecoveryTimerHandle;

	float FlightElapsedSeconds = 0.0f;
	float MaxFlightWaitSeconds = 1.5f;
};
