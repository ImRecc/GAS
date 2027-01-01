// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Chaos/ChaosEngineInterface.h"
#include "GASFeedbackData.h"
#include "GameplayTagContainer.h"
#include "Subsystems/WorldSubsystem.h"
#include "CombatEventBusSubsystem.generated.h"


class USceneComponent;

// 以下 16 个宏仅声明跨模块事件委托签名，具体发信方与收信方见下方 Broadcast* 函数注释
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
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatBusEncounterMusicStateChanged, bool, bActive, bool, bIsClimax);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatBusMusicDuckRequested, float, HoldSeconds, float, DuckMultiplier);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatBusMusicMuffleChanged, FName, Reason, bool, bEnable);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCombatBusMusicSuppressionClearRequested);

/**
 * 职责：关卡内全局单向事件总线，逻辑层只管发事件，音效/配乐/顿帧/HUD 等表现层各自订阅，零反向依赖。
 * 生命周期：仅在 GameWorld 随关卡自动创建，切关或退出 PIE 时自动销毁。
 * 追链路方法：全局搜 Broadcast* 找事件发信方，全局搜对应 On* 委托找所有收信监听方。
 * 规范约定：所有跨模块状态与表现通知均经此转发，禁止表现层反向回调逻辑层。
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

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Music")
	FOnCombatBusEncounterMusicStateChanged OnEncounterMusicStateChanged;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Music")
	FOnCombatBusMusicDuckRequested OnMusicDuckRequested;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Music")
	FOnCombatBusMusicMuffleChanged OnMusicMuffleChanged;

	UPROPERTY(BlueprintAssignable, Category = "GAS|EventBus|Music")
	FOnCombatBusMusicSuppressionClearRequested OnMusicSuppressionClearRequested;

	/** [发] UDoomAttributeSet | [收] UGASAudioSubsystem、UCombatJuiceSubsystem、UGASMusicDirectorSubsystem | 广播角色死亡，联动击杀音、死亡溶解、停循环音及弹出 Boss 主题/清空玩家压制。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus")
	void BroadcastActorDied(AActor* DeadActor, AActor* KillerActor);

	/** [发] UEnemyCombatDirector | [收] UGASAudioSubsystem | 请求播放敌怪战术语音喊话。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus")
	void BroadcastCombatBark(AActor* SpeakerActor, EGASFeedbackEvent BarkEvent, float VolumeScale = 1.0f);

	/** [发] UEnemyCombatDirector、UGA_Bot_SummonDrone、UGA_Bot_ThrowGrenade | [收] 暂无 C++ 订阅（预留蓝图/观测） | 广播敌怪角色分配、召唤或投雷等战术事件。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus")
	void BroadcastBotTacticalEvent(AActor* BotActor, FGameplayTag EventTag, FVector WorldLocation);

	/** [发] UGA_GrappleDash | [收] UGASMainHUDWidget | 向玩家面罩 HUD 施加瞬时位移与横滚惯性冲击。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Presentation")
	void BroadcastVisorImpulse(FVector2D LinearVelocityPx, float RollVelocityDeg = 0.0f);

	/** [发] UDoomAttributeSet | [收] UGASMusicDirectorSubsystem | 同步玩家低血量（<30%）状态以开关背景配乐低通压闷。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Presentation")
	void BroadcastPlayerLowHealthChanged(bool bIsLowHealth);

	/** [发] UFPSAnimFunctionLibrary::CFLF_ApplyDamageToTarget | [收] UGASAudioSubsystem、UCombatJuiceSubsystem、UGASMusicDirectorSubsystem | 广播有效受击，联动命中反馈音、闪白/顿帧与自由交火配乐切入。 */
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

	/** [发] ADoomBaseCharacter、UDroneFlightComponent、UEnemyAnimBase、UEnemyCombatDirector、ABotFlushGrenade、各 UGA_* | [收] UGASAudioSubsystem | 按事件类型播放通用 2D/3D 玩法音效。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Audio")
	void BroadcastGameplaySFX(
		EGASFeedbackEvent EventType,
		FVector Location = FVector::ZeroVector,
		AActor* ContextActor = nullptr,
		float VolumeScale = 1.0f,
		float PitchScale = 1.0f);

	/** [发] ADoomBaseCharacter、ADoomSmartNavLink、UDroneFlightComponent、UFPSAnimFunctionLibrary | [收] UGASAudioSubsystem | 按（事件，物理材质）查 DA_Feedback_Master 播表面音效与可选粒子（缺省回退 Default）。 */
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

	/** [发] UDroneFlightComponent、USpiderSwarmMovementComponent、UGA_GrappleDash、UGA_Bot_KamikazeExplode | [收] UGASAudioSubsystem | 按 LoopKey 启停附着在 Actor 上的持续循环音。 */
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

	/** [发] UDroneFlightComponent、USpiderSwarmMovementComponent、UGA_Bot_KamikazeExplode | [收] UGASAudioSubsystem | 实时调制持续循环音的 MetaSound 参数、音高、音量或低通截止频率。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Audio")
	void BroadcastManagedLoopModulation(
		AActor* OwnerActor,
		FName LoopKey,
		FName FloatParamName = NAME_None,
		float FloatParamValue = 0.0f,
		float PitchMultiplier = -1.0f,
		float VolumeMultiplier = 1.0f,
		float LowPassCutoffHz = -1.0f);

	/** [发] UDroneFlightComponent、UEnemyAnimBase、UGA_Bot_KamikazeExplode、UFPSAnimFunctionLibrary::CFLF_ExplodeRadialDamage | [收] UGASAudioSubsystem、UGASMusicDirectorSubsystem | 高威胁预警/爆炸时瞬时压低配乐与玩家普通 SFX 让位。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Audio")
	void BroadcastThreatPriorityDuck(float HoldSeconds = 0.85f, float MusicDuckMult = 0.35f, float PlayerSFXScale = 0.55f);

	/** [发] UGA_Bot_KamikazeExplode | [收] UCombatJuiceSubsystem | 驱动自爆体材质 CPD 预警脉冲发光强度。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Visual")
	void BroadcastWarningPulse(AActor* TargetActor, float PulseAlpha);

	/** [发] BP_EncounterManager | [收] UGASMusicDirectorSubsystem | 开战锁定战斗/高潮配乐并暂停脱战计时，清场解锁并进入战后留白回落探索。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Music")
	void BroadcastEncounterMusicStateChanged(bool bActive, bool bIsClimax = false);

	/** [发] 预留蓝图/开火事件（当前 C++ 无调用） | [收] UGASMusicDirectorSubsystem | 瞬时压低配乐音量（快压慢抬）为爆发音效让位。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Music")
	void BroadcastMusicDuckRequested(float HoldSeconds = 0.18f, float DuckMultiplier = 0.55f);

	/** [发] W_WeaponWheel_4Slot | [收] UGASMusicDirectorSubsystem | 按 Reason 引用计数开关配乐低通压闷，所有原因关闭后恢复通透。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Music")
	void BroadcastMusicMuffleChanged(FName Reason, bool bEnable);

	/** [发] UFPSAnimFunctionLibrary::CFLF_PrepareSafeLevelRestart | [收] UGASMusicDirectorSubsystem | 强制清空全部 Muffle 与 Duck 压制防切关残留，不强切当前战况曲目。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|EventBus|Music")
	void BroadcastClearMusicSuppression();
};
