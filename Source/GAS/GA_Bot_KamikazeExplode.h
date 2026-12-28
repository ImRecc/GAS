// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayTagContainer.h"
#include "GA_Bot_KamikazeExplode.generated.h"

class UCameraShakeBase;
class UMaterialInstanceDynamic;
class USceneComponent;
class UNiagaraSystem;

/**
 * 通用自爆 / 俯冲自爆技能 (UGA_Bot_KamikazeExplode)
 *
 * 同时服务贴地自爆蜘蛛（!bIs3DDive：红光预警后前扑自爆）与自爆旋翼无人机（bIs3DDive：预警后 3D 俯冲撞击自爆）：
 * - 激活时挂起 State.Enemy.Attacking，资产标签 Ability.Enemy.Attack.Kamikaze 可被 GA_Enemy_HitReact 自动打断；
 * - 引爆前若被玩家打断（弱点硬直 / 空中踩怪 KickBounce），立即清除定时器、复原材质自发光并无害结束；
 * - 引爆时先调用 CFLF_ExplodeRadialDamage(Avatar, Avatar, ...)，再对自身施加 99999 伤害走 DoomAttributeSet 标准死亡管线，
 *   保证 State.Dead / OnCharacterDeath / OnCharacterDied / ReleaseAttackToken 完整闭环。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_KamikazeExplode : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_KamikazeExplode();

	/** false = 贴地蜘蛛前扑/高抛自爆；true = 无人机 3D 直线俯冲撞击 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Mode")
	bool bIs3DDive = false;

	/** 地面蜘蛛是否使用固定飞行时长闭式高抛抛物线自爆 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Ground")
	bool bUseBallisticLeap = false;

	/** 高抛自爆固定滞空时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Ground", meta = (ClampMin = "0.30"))
	float BallisticFlightTimeSeconds = 0.77f;

	/** 高抛自爆对目标水平速度的提前量系数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Ground", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BallisticLeadFactor = 0.35f;

	/** 高抛自爆水平速度上限（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Ground", meta = (ClampMin = "200.0"))
	float BallisticMaxHorizSpeed = 1150.0f;

	/** 小于该距离时改走贴脸直扑兜底（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Ground", meta = (ClampMin = "50.0"))
	float BallisticPointBlankDistCm = 240.0f;

	/** 起爆前高亮度红光预警时长（秒，给玩家反应/打断窗口） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Timing", meta = (ClampMin = "0.05"))
	float WarningSeconds = 0.55f;

	/** 地面蜘蛛前扑水平初速度（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Ground", meta = (ClampMin = "100.0"))
	float GroundLungeSpeed = 820.0f;

	/** 地面蜘蛛前扑垂直抬升初速度（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Ground", meta = (ClampMin = "0.0"))
	float GroundLungeZ = 220.0f;

	/** 3D 俯冲飞行速度（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "200.0"))
	float DiveSpeed = 1250.0f;

	/** 3D 俯冲追踪转向角速度上限（deg/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "0.0"))
	float DiveTurnRateDeg = 120.0f;

	/** 冲锋/俯冲开始后超过该时长仍未撞击则强制原地引爆（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Timing", meta = (ClampMin = "0.1"))
	float MaxAttackSeconds = 0.90f;

	/** 进入目标多近（cm）即立即引爆 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Damage", meta = (ClampMin = "30.0"))
	float TriggerProximityRadius = 165.0f;

	/** 爆炸伤害半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Damage", meta = (ClampMin = "50.0"))
	float ExplosionRadius = 260.0f;

	/** 爆炸基础伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Damage", meta = (ClampMin = "1.0"))
	float ExplosionDamage = 28.0f;

	/** 爆炸冲击波推力 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Damage", meta = (ClampMin = "0.0"))
	float ExplosionImpulse = 1200.0f;

	/** 预警脉冲自发光颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback")
	FLinearColor WarningPulseColor = FLinearColor(4.0f, 0.25f, 0.05f, 1.0f);

	/** 预警自发光强度峰值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "1.0"))
	float WarningPulseMaxStrength = 8.0f;

	/** 引爆粒子特效（为空时回退 NS_ImpactSparks_Armor） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback")
	TObjectPtr<UNiagaraSystem> ExplosionVFX = nullptr;

	/** 引爆粒子特效缩放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback")
	FVector ExplosionVFXScale = FVector(1.0f, 1.0f, 1.0f);

	/** 引爆摄像机震动类（为空时自动加载 CS_Explosion_C） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback")
	TSubclassOf<UCameraShakeBase> ExplosionCameraShakeClass;

	/** 震屏内半径（满强度距离，cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.0"))
	float CameraShakeInnerRadius = 250.0f;

	/** 震屏外半径（归零距离，cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "10.0"))
	float CameraShakeOuterRadius = 1200.0f;

	/** 震屏衰减指数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.1"))
	float CameraShakeFalloff = 1.0f;

	/** 引爆无阴影瞬态火光颜色 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback")
	FLinearColor ImpactFlashColor = FLinearColor(1.0f, 0.42f, 0.08f, 1.0f);

	/** 引爆瞬态火光强度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.0"))
	float ImpactFlashIntensity = 9000.0f;

	/** 引爆瞬态火光半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "50.0"))
	float ImpactFlashRadius = 650.0f;

	/** 引爆瞬态火光寿命（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.02"))
	float ImpactFlashLifeTime = 0.12f;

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
	struct FCachedMIDState
	{
		TWeakObjectPtr<UMaterialInstanceDynamic> MID;
		float OrigStrengthA = 1.0f; // "Emissive Strenght"
		float OrigStrengthB = 1.0f; // "EmissiveStrength"
		FLinearColor OrigTint = FLinearColor::White;
	};

	AActor* ResolveHostileTarget(AActor* Avatar) const;
	void SetupWarningVisuals(AActor* Avatar);
	void RestoreWarningVisuals(AActor* Avatar);
	void TickWarningVisuals();
	void OnWarningFinished();
	void TickDiveAndProximity();
	void DetonateAndSelfDestruct();

	UPROPERTY()
	TWeakObjectPtr<AActor> LockedTarget;

	UPROPERTY()
	TWeakObjectPtr<USceneComponent> ScaledVisualComp;

	TArray<FCachedMIDState> CachedMIDs;
	FVector CachedMeshRelScale = FVector::OneVector;

	FTimerHandle WarningVisualTimerHandle;
	FTimerHandle WarningTimerHandle;
	FTimerHandle AttackTickTimerHandle;

	float WarningElapsedSeconds = 0.0f;
	float AttackElapsedSeconds = 0.0f;
	float ActiveMaxAttackSeconds = 0.90f;
	bool bHasDetonated = false;
};
