// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Chaos/ChaosEngineInterface.h"
#include "GASFeedbackData.h"
#include "GameplayTagContainer.h"
#include "Subsystems/WorldSubsystem.h"
#include "CombatEventBusSubsystem.generated.h"

class USceneComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatBusActorDied, AActor*, DeadActor, AActor*, KillerActor);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCombatBusBarkRequested, AActor*, SpeakerActor, EGASFeedbackEvent, BarkEvent, float, VolumeScale);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCombatBusBotTacticalEvent, AActor*, BotActor, FGameplayTag, EventTag, FVector, WorldLocation);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatBusVisorImpulseRequested, FVector2D, LinearVelocityPx, float, RollVelocityDeg);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatBusPlayerLowHealthChanged, bool, bIsLowHealth);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_EightParams(FOnCombatBusCombatHitOccurred, AActor*, InstigatorActor, AActor*, VictimActor, bool, bIsWeakspot, float, EffectiveDamage, bool, bVictimDiedNow, FVector, HitLocation, FVector, HitNormal, EPhysicalSurface, VictimSurface);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FOnCombatBusGameplaySFXRequested, EGASFeedbackEvent, EventType, FVector, Location, AActor*, ContextActor, float, VolumeScale, float, PitchScale);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_EightParams(FOnCombatBusSurfaceFeedbackRequested, EGASFeedbackEvent, EventType, EPhysicalSurface, SurfaceType, FVector, Location, FVector, Normal, AActor*, ContextActor, float, VolumeScale, float, PitchScale, USceneComponent*, AttachedTo);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_EightParams(FOnCombatBusManagedLoopRequested, AActor*, OwnerActor, bool, bStart, EGASFeedbackEvent, EventType, FName, LoopKey, bool, bAutoDetectSurface, EPhysicalSurface, OverrideSurface, float, FadeSeconds, float, VolumeScale);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_SevenParams(FOnCombatBusManagedLoopModulationRequested, AActor*, OwnerActor, FName, LoopKey, FName, FloatParamName, float, FloatParamValue, float, PitchMultiplier, float, VolumeMultiplier, float, LowPassCutoffHz);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCombatBusThreatPriorityDuckRequested, float, HoldSeconds, float, MusicDuckMult, float, PlayerSFXScale);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatBusWarningPulseRequested, AActor*, TargetActor, float, PulseAlpha);

/**
 * 单向解耦轻量事件总线 (D6-A Phase 4 完整收口)
 *
 * 逻辑层（GA / AttributeSet / Director / Flight / NavLink）只向总线发布强类型语义事件；
 * 表现层（UGASAudioSubsystem / UCombatJuiceSubsystem / UGASMainHUDWidget）单向订阅监听，
 * 实现零反向依赖。
 */
UCLASS()
class GAS_API UCombatEventBusSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus")
	FOnCombatBusActorDied OnActorDied;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus")
	FOnCombatBusBarkRequested OnCombatBarkRequested;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus")
	FOnCombatBusBotTacticalEvent OnBotTacticalEvent;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Presentation")
	FOnCombatBusVisorImpulseRequested OnVisorImpulseRequested;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Presentation")
	FOnCombatBusPlayerLowHealthChanged OnPlayerLowHealthChanged;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Presentation")
	FOnCombatBusCombatHitOccurred OnCombatHitOccurred;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Audio")
	FOnCombatBusGameplaySFXRequested OnGameplaySFXRequested;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Audio")
	FOnCombatBusSurfaceFeedbackRequested OnSurfaceFeedbackRequested;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Audio")
	FOnCombatBusManagedLoopRequested OnManagedLoopRequested;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Audio")
	FOnCombatBusManagedLoopModulationRequested OnManagedLoopModulationRequested;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Audio")
	FOnCombatBusThreatPriorityDuckRequested OnThreatPriorityDuckRequested;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Visual")
	FOnCombatBusWarningPulseRequested OnWarningPulseRequested;

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus")
	void BroadcastActorDied(AActor* DeadActor, AActor* KillerActor);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus")
	void BroadcastCombatBark(AActor* SpeakerActor, EGASFeedbackEvent BarkEvent, float VolumeScale = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus")
	void BroadcastBotTacticalEvent(AActor* BotActor, FGameplayTag EventTag, FVector WorldLocation);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Presentation")
	void BroadcastVisorImpulse(FVector2D LinearVelocityPx, float RollVelocityDeg = 0.0f);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Presentation")
	void BroadcastPlayerLowHealthChanged(bool bIsLowHealth);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Presentation")
	void BroadcastCombatHit(
		AActor* InstigatorActor,
		AActor* VictimActor,
		bool bIsWeakspot,
		float EffectiveDamage,
		bool bVictimDiedNow,
		FVector HitLocation = FVector::ZeroVector,
		FVector HitNormal = FVector::UpVector,
		EPhysicalSurface VictimSurface = EPhysicalSurface::SurfaceType_Default);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Audio")
	void BroadcastGameplaySFX(
		EGASFeedbackEvent EventType,
		FVector Location = FVector::ZeroVector,
		AActor* ContextActor = nullptr,
		float VolumeScale = 1.0f,
		float PitchScale = 1.0f);


	/**
	 * 由 UGASAudioSubsystem 监听，在 DA_Feedback_Master 先精确查 (EventType, SurfaceType) 再回退 Default，同时触发 2D/3D 音效与可选 VFX（Impact/Footstep 受单帧并发上限与威胁压低约束）。
	 * 非直观参数：Location 为零时回退 ContextActor 位置；Normal 控无附着 VFX 朝向（Impact 时沿法线外推 5cm）；AttachedTo 非空时改为挂接组件跟随播放。
	 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Audio")
	void BroadcastSurfaceFeedback(
		EGASFeedbackEvent EventType,
		EPhysicalSurface SurfaceType = EPhysicalSurface::SurfaceType_Default,
		FVector Location = FVector::ZeroVector,
		FVector Normal = FVector::UpVector,
		AActor* ContextActor = nullptr,
		float VolumeScale = 1.0f,
		float PitchScale = 1.0f,
		USceneComponent* AttachedTo = nullptr);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Audio")
	void BroadcastManagedLoop(
		AActor* OwnerActor,
		bool bStart,
		EGASFeedbackEvent EventType = EGASFeedbackEvent::None,
		FName LoopKey = NAME_None,
		bool bAutoDetectSurface = false,
		EPhysicalSurface OverrideSurface = EPhysicalSurface::SurfaceType_Default,
		float FadeSeconds = 0.12f,
		float VolumeScale = 1.0f);

	/**
	 * 调制持续循环音参数：
	 * - 若 FloatParamName 非空：优先写入 MetaSound 浮点参数（若为 SpeedNorm 且底层非 MetaSound，则由 AudioSubsystem 自动回退使用 Pitch/Volume/LPF）
	 * - 若 PitchMultiplier > 0：更新音高与音量
	 * - 若 LowPassCutoffHz > 0：更新低通滤波截止频率
	 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Audio")
	void BroadcastManagedLoopModulation(
		AActor* OwnerActor,
		FName LoopKey,
		FName FloatParamName = NAME_None,
		float FloatParamValue = 0.0f,
		float PitchMultiplier = -1.0f,
		float VolumeMultiplier = 1.0f,
		float LowPassCutoffHz = -1.0f);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Audio")
	void BroadcastThreatPriorityDuck(float HoldSeconds = 0.85f, float MusicDuckMult = 0.35f, float PlayerSFXScale = 0.55f);

	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Visual")
	void BroadcastWarningPulse(AActor* TargetActor, float PulseAlpha);
};
