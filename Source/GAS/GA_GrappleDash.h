// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_GrappleDash.generated.h"

class AGrappleAnchorBase;
class UAbilityTask_ApplyRootMotionMoveToActorForce;
class UAbilityTask_WaitGameplayEvent;
class UAnimMontage;
class UCableComponent;
class UCameraShakeBase;
class UCurveFloat;
class UCurveVector;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraSystem;

/**
 * 流程：瞄准锚点按F → ①起手微顿减速(Bite) → ②弧线高速拉向锚点(Pull) → ③临近锚点自动高抛越障(Pop)；拉拽中途按空格可提前跳断(JumpCancel)
 * 调参：GA_GrappleDash 蓝图面板（高频手感在主区，插值/曲线/绳索几何折进高级区）+ DA_Feedback_Master（Grapple* 音效槽位）
 * 验收：PIE 对准场景锚点按 F 触发四拍牵引与空格跳断，控制台输入 gas.audio.trace 1 核对四段音效事件
 */
UCLASS(Blueprintable)
class GAS_API UGA_GrappleDash : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_GrappleDash();

	// --- Beat 1: 咬合微蓄力 ---
	/** 起手钩索飞射与顿帧蓄力时长；调大出钩前悬停张力更强，调小则更干脆直接进入拉拽。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat1_Bite", meta = (ClampMin = "0.02", UIMin = "0.03", UIMax = "0.30", ForceUnits = "s"))
	float BiteDurationSec = 0.09f;

	/** 起手微顿期间的滞空重力倍率；调小空中悬停更稳，调大则出钩瞬间下坠更明显。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat1_Bite", meta = (ClampMin = "0.0", ClampMax = "2.0", UIMin = "0.0", UIMax = "1.0"))
	float BiteGravityScale = 0.15f;

	/** 起手瞄准咬合时的镜头视角；调小聚拢拉近的蓄力张力更强，调大则视野变化更平缓。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat1_Bite", meta = (ClampMin = "60.0", ClampMax = "120.0", UIMin = "75.0", UIMax = "100.0", ForceUnits = "deg"))
	float BiteFOV = 86.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat1_Bite")
	float BiteFOVInterpSpeed = 24.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat1_Bite")
	float BiteCameraRollDeg = -2.6f;

	// --- Beat 2: 高速弧线牵引 ---
	/** 飞向锚点的基准牵引速度；调大拉拽更迅猛有爆发感，调小则飞行过程更慢更易观察落点。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "600.0", UIMin = "1200.0", UIMax = "5000.0", ForceUnits = "cm/s"))
	float PullSpeedCmPerSec = 2750.0f;

	/** 近距离勾拽的最短飞行时长下限；调大可避免贴脸勾拽瞬移眩晕，调小近距突进更凌厉。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "0.08", UIMin = "0.10", UIMax = "0.50", ForceUnits = "s"))
	float MinPullDurationSec = 0.20f;

	/** 远距离勾拽的最长飞行时长上限；调大远程拉拽更从容，调小则远距也会强制高速到位。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "0.15", UIMin = "0.30", UIMax = "1.50", ForceUnits = "s"))
	float MaxPullDurationSec = 0.68f;

	/** 牵引路径中段向上拱起的弧度高度；调大越过障碍更轻松且有荡跃感，调小则更贴近直线突进。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "250.0", ForceUnits = "cm"))
	float ArcPeakHeightCm = 65.0f;

	/** 距锚点多远时提前松绳转入高抛；调大更早甩出、越障更宽松，调小则贴得更近才撒手。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "0.0", UIMin = "50.0", UIMax = "300.0", ForceUnits = "cm"))
	float EarlyReleaseDistanceCm = 140.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat2_Pull")
	float EarlyReleaseHeightOffsetCm = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat2_Pull")
	float ReachedDestinationDistanceCm = 75.0f;

	/** 高速拉拽时撑开的广角视野；调大极速冲刺的速度冲击力更强，调小则边缘畸变和眩晕感更低。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "70.0", ClampMax = "130.0", UIMin = "90.0", UIMax = "120.0", ForceUnits = "deg"))
	float PullTargetFOV = 104.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat2_Pull")
	float PullFOVInterpSpeed = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat2_Pull")
	float PullCameraRollDeg = -1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "0.03"))
	float SpeedLinesPulseIntervalSec = 0.09f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat2_Pull")
	float SpeedLinesStrength = 0.14f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat2_Pull")
	TObjectPtr<UCurveVector> PathOffsetCurveOverride = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat2_Pull")
	TObjectPtr<UCurveFloat> TimeMappingCurveOverride = nullptr;

	// --- Beat 3: 末端高抛越障 ---
	/** 末端松绳时向前甩出的默认冲量；调大越过高台后的落点更远，调小则更容易稳稳停在锚点旁。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop", meta = (ClampMin = "0.0", UIMin = "300.0", UIMax = "1800.0", ForceUnits = "cm/s"))
	float DefaultPopForwardSpeed = 900.0f;

	/** 末端松绳时向上托举的默认跃升速度；调大腾空更高更易翻上高沿，调小则更贴地迅速衔接落地。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop", meta = (ClampMin = "0.0", UIMin = "200.0", UIMax = "1200.0", ForceUnits = "cm/s"))
	float DefaultPopUpwardSpeed = 660.0f;

	/** 钩爪结束后回落的常态基准视角；需与角色默认视野对齐，调大或调小会改变收尾回正的目标视野。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop", meta = (ClampMin = "60.0", ClampMax = "120.0", UIMin = "75.0", UIMax = "110.0", ForceUnits = "deg"))
	float RestoreFOV = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Beat3_VaultPop")
	float RestoreFOVInterpSpeed = 8.0f;

	/** 钩爪脱手后的技能冷却间隔；调大限制连续空战连勾频率，调小则可更快衔接下一次拉拽。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "3.0", ForceUnits = "s"))
	float PostGrappleCooldownSec = 0.45f;

	// --- Beat 4: 中途跳断 ---
	/** 拉拽中途按空格跳断后的前向惯性；调大空中甩射飞跃更远，调小则更容易在半空急停控距。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat4_JumpCancel", meta = (ClampMin = "0.0", UIMin = "300.0", UIMax = "1800.0", ForceUnits = "cm/s"))
	float JumpCancelForwardSpeed = 960.0f;

	/** 拉拽中途按空格跳断时的额外腾空高度；调大上抛滞空更久便于空中开火，调小则更快落回地面。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat4_JumpCancel", meta = (ClampMin = "0.0", UIMin = "200.0", UIMax = "1200.0", ForceUnits = "cm/s"))
	float JumpCancelUpwardSpeed = 680.0f;

	// --- 视觉特效 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Visuals")
	FVector CableStartCameraOffset = FVector(28.0f, -22.0f, -14.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Visuals")
	float CableWidth = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Visuals")
	int32 CableNumSegments = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Visuals")
	int32 CableSolverIterations = 2;

	/** 能量绳索主材质覆写；留空使用核心资产表默认材质，替换后即时改变绳索外观质感。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	TSoftObjectPtr<UMaterialInterface> CableMaterialOverride;

	/** 钩爪咬合锚点瞬间爆发的主火花特效；留空回退默认蓝青火花，替换可调整命中视觉冲击力。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	TSoftObjectPtr<UNiagaraSystem> LatchSparkVFX;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Visuals")
	FLinearColor CableEmissiveColor = FLinearColor(0.10f, 1.0f, 0.55f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Grapple|Visuals")
	float CableEmissiveIntensity = 12.0f;

	/** 高速拉拽阶段的持续镜头震动资产；更换更强或更柔的震屏资产可调节飞行颠簸感，清空则关闭。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	TSoftClassPtr<UCameraShakeBase> PullCameraShakeClass;

	/** 咬合锚点瞬间的短促冲击震屏资产；用于强化勾中刹那的顿挫打击感，清空则仅保留音效与火花。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	TSoftClassPtr<UCameraShakeBase> LatchCameraShakeClass;

	// --- 预留可选第一人称甩钩蒙太奇插槽 ---
	/** 第一人称手臂出钩蒙太奇插槽；配置后起手叠加手臂甩钩动作，留空则仅由程序化手臂冲量驱动。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Animation")
	TObjectPtr<UAnimMontage> OptionalGrappleLaunchMontage = nullptr;

	virtual bool CanActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr,
		const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

protected:
	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled) override;

private:
	void StartPullPhase();
	void UpdateCableVisual();
	void PulseSpeedLines();
	void TriggerCameraShakeSafe(const TSoftClassPtr<UCameraShakeBase>& ShakeSoftClass, float Scale) const;
	void TriggerSpeedLinesSafe(float Strength) const;
	void EnsureCableComponent(AActor* Avatar);
	void EnsureRuntimeCurves();
	FVector ComputeHorizontalPullDir() const;

	UFUNCTION()
	void OnPullFinished(bool DestinationReached, bool TimedOut, FVector FinalTargetLocation);

	UFUNCTION()
	void OnJumpCancelEventReceived(FGameplayEventData Payload);

	UPROPERTY(Transient)
	TWeakObjectPtr<AGrappleAnchorBase> ActiveAnchor;

	UPROPERTY(Transient)
	TObjectPtr<UCableComponent> ActiveCableComp = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ActiveCableMID = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCurveVector> RuntimePathCurve = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCurveFloat> RuntimeTimeCurve = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_ApplyRootMotionMoveToActorForce> PullTask = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_WaitGameplayEvent> JumpCancelTask = nullptr;

	FTimerHandle BiteTimerHandle;
	FTimerHandle CableUpdateTimerHandle;
	FTimerHandle SpeedLinesTimerHandle;

	FVector CachedPullDirHorizontal = FVector::ForwardVector;
	double BiteStartWorldTime = 0.0;
	double NextAllowedGrappleTime = -10.0;
	float SavedGravityScale = 2.0f;
	bool bGravityModified = false;
	bool bIsCableTaut = false;
	bool bHasEndedCleanup = false;
};
