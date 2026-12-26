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
 * 只狼式四拍钩爪技能 (UGA_GrappleDash)
 *
 * Beat 1 (Bite 咬合微蓄力 0.09s)：压平下落重力 + 钩索飞射 + 微缩 FOV + 左下腕发射冲量 + 2D 发射声
 * Beat 2 (Pull 非线性弧线高速牵引)：ApplyRootMotionMoveToComponentForce + 上拱曲线 + 绷直能量绳 + 锚点蓝青火花/瞬态闪光 + 金属咬合声/收绳循环 + 速度线/FOV 张开（全程可腰射）
 * Beat 3 (Vault Pop 末端高抛越障)：提前 140cm 释放，SetVelocity 注入前上方抛射速度 + 破风声 + 手臂轻盈上扬
 * Beat 4 (Jump Cancel 中途跳断)：牵引中按 Space 触发 Event.Grapple.JumpCancel，立刻释放并保留前上方惯性
 */
UCLASS(Blueprintable)
class GAS_API UGA_GrappleDash : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_GrappleDash();

	// --- Beat 1: 咬合微蓄力 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat1_Bite", meta = (ClampMin = "0.02"))
	float BiteDurationSec = 0.09f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat1_Bite", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float BiteGravityScale = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat1_Bite")
	float BiteFOV = 86.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat1_Bite")
	float BiteFOVInterpSpeed = 24.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat1_Bite")
	float BiteCameraRollDeg = -2.6f;

	// --- Beat 2: 高速弧线牵引 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "600.0"))
	float PullSpeedCmPerSec = 2750.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "0.08"))
	float MinPullDurationSec = 0.20f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "0.15"))
	float MaxPullDurationSec = 0.68f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	float ArcPeakHeightCm = 65.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	float EarlyReleaseDistanceCm = 140.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	float EarlyReleaseHeightOffsetCm = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	float ReachedDestinationDistanceCm = 75.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	float PullTargetFOV = 104.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	float PullFOVInterpSpeed = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	float PullCameraRollDeg = -1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull", meta = (ClampMin = "0.03"))
	float SpeedLinesPulseIntervalSec = 0.09f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	float SpeedLinesStrength = 0.14f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	TObjectPtr<UCurveVector> PathOffsetCurveOverride = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat2_Pull")
	TObjectPtr<UCurveFloat> TimeMappingCurveOverride = nullptr;

	// --- Beat 3: 末端高抛越障 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop")
	float DefaultPopForwardSpeed = 900.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop")
	float DefaultPopUpwardSpeed = 660.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop")
	float RestoreFOV = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop")
	float RestoreFOVInterpSpeed = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat3_VaultPop", meta = (ClampMin = "0.0"))
	float PostGrappleCooldownSec = 0.45f;

	// --- Beat 4: 中途跳断 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat4_JumpCancel")
	float JumpCancelForwardSpeed = 960.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Beat4_JumpCancel")
	float JumpCancelUpwardSpeed = 680.0f;

	// --- 视觉特效（零外部下载，复用 CableComponent + 现有火花/震屏） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	FVector CableStartCameraOffset = FVector(28.0f, -22.0f, -14.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	float CableWidth = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	int32 CableNumSegments = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	int32 CableSolverIterations = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	TSoftObjectPtr<UMaterialInterface> CableMaterialOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	TSoftObjectPtr<UNiagaraSystem> LatchSparkVFX;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	FLinearColor CableEmissiveColor = FLinearColor(0.10f, 1.0f, 0.55f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	float CableEmissiveIntensity = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	TSoftClassPtr<UCameraShakeBase> PullCameraShakeClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Visuals")
	TSoftClassPtr<UCameraShakeBase> LatchCameraShakeClass;

	// --- 预留可选第一人称甩钩蒙太奇插槽 ---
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
