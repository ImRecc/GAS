// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "EnemyMovesetData.h"
#include "GameplayTagContainer.h"
#include "GA_Bot_KamikazeExplode.generated.h"

class UCameraShakeBase;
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

	/** 地面蜘蛛变体：快跳 / 短引信瞬爆前摇与直接起爆距离 (Phase 2 D1-A) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Variants", meta = (ClampMin = "0.05"))
	float InstantLeapWarningSeconds = 0.16f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Variants", meta = (ClampMin = "0.05"))
	float InstantProximityWarningSeconds = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Variants", meta = (ClampMin = "80.0"))
	float InstantProximityDirectDetonateDistCm = 275.0f;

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

	/** 自爆无人机跃升高点相对玩家的最小/最大仰角（度，硬上限 75° 防 90° 垂直砸顶） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "20.0", ClampMax = "75.0"))
	float DiveApexElevationMinDeg = 50.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "20.0", ClampMax = "75.0"))
	float DiveApexElevationMaxDeg = 65.0f;

	/** 锁定后爬升至高点的时长与速度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "0.15"))
	float DiveClimbDurationSeconds = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "300.0"))
	float DiveClimbSpeed = 2200.0f;

	/** 高点距离系数（相对玩家 2D 距离比例，决定爬升至玩家前方多远） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "0.15", ClampMax = "1.0"))
	float DiveApexDistanceRatio = 0.55f;

	/** 高点距玩家最小/最大水平半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "150.0"))
	float DiveApexMinRadiusCm = 360.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "250.0"))
	float DiveApexMaxRadiusCm = 680.0f;

	/** 抵达高点判定半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "30.0"))
	float DiveClimbArrivalRadiusCm = 95.0f;

	/** 爬升速度追随插值速率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "2.0"))
	float DiveClimbAccelInterpSpeed = 16.0f;

	/** 抵达高点压头停顿给玩家反应窗口的时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float DiveApexHangSeconds = 0.06f;

	/** 俯冲加速起始速度 -> 末端峰值速度与幂指数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "200.0"))
	float DiveStartSpeed = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "400.0"))
	float DiveEndSpeed = 3000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "0.5", ClampMax = "4.0"))
	float DiveAccelExponent = 1.30f;

	/** 高点相对玩家的最小/最大高差封顶与顶棚净空 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "150.0"))
	float DiveMinApexHeightOffsetCm = 340.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "300.0"))
	float DiveMaxApexHeightOffsetCm = 950.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Dive", meta = (ClampMin = "40.0"))
	float DiveApexCeilingClearanceCm = 110.0f;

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

	/** 自爆无人机俯冲攀升起始/峰值音高 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.5"))
	float DiveRampPitchStart = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.8"))
	float DiveRampPitchEnd = 1.75f;

	/** 自爆无人机俯冲高频蜂鸣起始/末端间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.03"))
	float DiveBeepIntervalStart = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.02"))
	float DiveBeepIntervalEnd = 0.055f;

	/** 引爆瞬间强切攀升音后保留的极短真空截断时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Kamikaze|Feedback", meta = (ClampMin = "0.0", ClampMax = "0.1"))
	float PreDetonationCutoutSeconds = 0.030f;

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
	void SetupWarningVisuals(AActor* Avatar);
	void RestoreWarningVisuals(AActor* Avatar);
	void TickWarningVisuals();
	void TickClimbToApex();
	void EnterApexHang();
	void OnWarningFinished();
	void TickDiveAndProximity();
	void DetonateAndSelfDestruct();
	void ExecuteFinalDetonation();

	UPROPERTY()
	TWeakObjectPtr<AActor> LockedTarget;

	UPROPERTY()
	TWeakObjectPtr<USceneComponent> ScaledVisualComp;

	FVector CachedMeshRelScale = FVector::OneVector;

	FTimerHandle WarningVisualTimerHandle;
	FTimerHandle WarningTimerHandle;
	FTimerHandle ClimbTimerHandle;
	FTimerHandle ApexHangTimerHandle;
	FTimerHandle AttackTickTimerHandle;
	FTimerHandle DetonationCutoutTimerHandle;

	FVector DiveApexLocation = FVector::ZeroVector;
	float ClimbElapsedSeconds = 0.0f;
	float WarningElapsedSeconds = 0.0f;
	float AttackElapsedSeconds = 0.0f;
	float ActiveMaxAttackSeconds = 0.90f;
	float DiveStartDistCm = 1200.0f;
	float DiveBeepAccumSec = 0.0f;
	ESpiderKamikazeVariant ActiveSpiderVariant = ESpiderKamikazeVariant::Standard;
	bool bHasDetonated = false;
	bool bFinalDetonationExecuted = false;
};
