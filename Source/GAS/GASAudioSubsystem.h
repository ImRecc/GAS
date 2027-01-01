// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/DeveloperSettings.h"
#include "GASFeedbackData.h"
#include "GASAudioSubsystem.generated.h"

class UAudioComponent;
class UNiagaraComponent;
class USoundBase;
class USceneComponent;
struct FHitResult;

/**
 * 音频与反馈编辑器配置面板 (UGASAudioSettings)
 * @Purpose 在 UE 编辑器中通过【Edit -> Project Settings -> Game -> GAS Audio Director】配置全局材质反馈库与并发预算
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "GAS Audio Director / 音效与反馈库配置"))
class GAS_API UGASAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UGASAudioSettings();

	/** 全局材质与事件反馈总库 DataAsset（DA_Feedback_Master） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Library")
	TSoftObjectPtr<UGASFeedbackLibraryData> DefaultFeedbackLibrary;

	/** 空反馈槽位是否打印 [FeedbackStub] 日志与屏幕提示（等待后续音频/VFX填充时用于定位触发点） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Debug")
	bool bLogMissingFeedbackStubs = true;

	/** 单帧允许触发的 Impact/Footstep 反馈最大路数（防霰弹/三连发密集撞墙炸音与粒子尖峰） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Budget", meta = (ClampMin = "1", ClampMax = "32"))
	int32 MaxImpactFeedbackPerFrame = 4;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnPlayerCombatHitFeedback, bool, bIsWeakspot, bool, bIsKill);

/** 托管的持续循环音效/VFX实例（供滑铲、贴墙滑行等有明确 Start/End 的持续状态安全启停与切材质） */
USTRUCT()
struct FGASManagedLoopInstance
{
	GENERATED_BODY()

	TWeakObjectPtr<AActor> OwnerActor;
	FName LoopKey = NAME_None;
	EGASFeedbackEvent EventType = EGASFeedbackEvent::None;
	TEnumAsByte<EPhysicalSurface> SurfaceType = EPhysicalSurface::SurfaceType_Default;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AudioComp = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> VFXComp = nullptr;

	float BaseVolume = 1.0f;
};

/**
 * 全局音效与托管循环子系统 (UGASAudioSubsystem)
 * @Purpose 继承 UWorldSubsystem，随游戏关卡生命周期自动创建与清理；专注数据驱动 SFX/VFX 反馈与持续循环音管理（动态配乐与常驻 2D 环境底噪已独立拆分至 UGASMusicDirectorSubsystem）
 */
UCLASS()
class GAS_API UGASAudioSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** 玩家攻击命中/弱点/击杀反馈多播委托（供 HUD 准星 HitMarker 订阅） */
	UPROPERTY(BlueprintAssignable, Category = "GAS Audio|Events")
	FOnPlayerCombatHitFeedback OnPlayerCombatHitFeedback;

	/** 获取当前音频子系统调试状态摘要 */
	UFUNCTION(BlueprintPure, Category = "GAS Audio|Debug")
	FString GetAudioDebugString() const;

	/** 获取当前所有托管循环实例的调试摘要 */
	UFUNCTION(BlueprintPure, Category = "GAS Audio|Debug")
	FString GetManagedLoopsDebugString() const;

	/** 按事件与物理材质播放音效与 Niagara VFX（Location 为零时自动回退至 ContextActor 位置；空槽位打印 [FeedbackStub]） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback", meta = (AdvancedDisplay = "VolumeScale,PitchScale,AttachedTo"))
	bool PlaySurfaceFeedback(
		EGASFeedbackEvent EventType,
		EPhysicalSurface SurfaceType = EPhysicalSurface::SurfaceType_Default,
		FVector Location = FVector::ZeroVector,
		FVector Normal = FVector::UpVector,
		AActor* ContextActor = nullptr,
		float VolumeScale = 1.0f,
		float PitchScale = 1.0f,
		USceneComponent* AttachedTo = nullptr);

	/** 便捷播放游戏事件音效（2D 或 3D 默认表面） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback")
	bool PlayGameplaySFX(
		EGASFeedbackEvent EventType,
		FVector Location = FVector::ZeroVector,
		AActor* ContextActor = nullptr,
		float VolumeScale = 1.0f,
		float PitchScale = 1.0f);

	/** 射线检测 Actor 脚下物理材质并触发对应脚步反馈 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback")
	bool TriggerActorFootstep(AActor* StepActor, float VolumeScale = 1.0f, float PitchScale = 1.0f);

	/** 统一受击反馈（仅玩家造成伤害时播放 2D HitMarker；同时在受击点触发材质反馈） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback")
	void NotifyCombatHit(
		AActor* InstigatorActor,
		AActor* VictimActor,
		bool bIsWeakspot = false,
		FVector HitLocation = FVector::ZeroVector,
		FVector HitNormal = FVector::UpVector,
		EPhysicalSurface VictimSurface = EPhysicalSurface::SurfaceType_Default);

	/** 玩家击杀确认音效入口 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback")
	void NotifyCombatKill(AActor* KillerActor, AActor* VictimActor);

	/** 高危预警（狙击大灯泡 / 自爆无人机逼近）临时压低非威胁玩家枪声与脚步，确保警告穿透混音 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback")
	void TriggerThreatPriorityDuck(float HoldSeconds = 0.85f, float MusicDuckMult = 0.35f, float PlayerSFXVolumeScale = 0.55f);

	/** 立即清除威胁优先级压低状态（供软重生/关卡重启调用） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback")
	void ClearThreatPriorityDuck();

	/** 获取并缓存 DefaultFeedbackLibrary 资产 */
	UFUNCTION(BlueprintPure, Category = "GAS Audio|Feedback")
	UGASFeedbackLibraryData* GetFeedbackLibrary() const;

	/** 启动托管的持续循环反馈（如滑铲/贴墙滑行；同 LoopKey 防重复叠加，自动检测脚下材质） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback|Loop", meta = (AdvancedDisplay = "bAutoDetectSurfaceBelow,OverrideSurface,FadeInSeconds,VolumeScale"))
	bool StartManagedLoop(
		AActor* OwnerActor,
		EGASFeedbackEvent EventType = EGASFeedbackEvent::SlideLoop,
		FName LoopKey = FName(TEXT("Slide")),
		bool bAutoDetectSurfaceBelow = true,
		EPhysicalSurface OverrideSurface = EPhysicalSurface::SurfaceType_Default,
		float FadeInSeconds = 0.08f,
		float VolumeScale = 1.0f);

	/** 停止并淡出指定 LoopKey 的托管循环（GA 的 End / OnCancelled 接入此节点） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback|Loop")
	void StopManagedLoop(
		AActor* OwnerActor,
		FName LoopKey = FName(TEXT("Slide")),
		float FadeOutSeconds = 0.15f);

	/** 在持续滑铲/滑行过程中检测到脚下材质变化时平滑交叉切换循环音（可选低频调用） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback|Loop")
	bool UpdateManagedLoopSurface(
		AActor* OwnerActor,
		FName LoopKey = FName(TEXT("Slide")),
		float CrossfadeSeconds = 0.12f,
		float VolumeScale = 1.0f);

	/** 强制停止某个 Actor 上所有正在播放的托管循环（角色死亡时自动清理用） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback|Loop")
	void StopAllManagedLoopsForActor(AActor* OwnerActor, float FadeOutSeconds = 0.12f);

	/** 查询指定 Actor 与 LoopKey 当前是否有循环音频处于激活状态 */
	UFUNCTION(BlueprintPure, Category = "GAS Audio|Feedback|Loop")
	bool IsManagedLoopActive(AActor* OwnerActor, FName LoopKey = NAME_None) const;

	/** 动态调节活跃托管循环的音高与相对音量（供无人机随速度变调等连续调制） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback|Loop")
	bool SetManagedLoopPitchAndVolume(
		AActor* OwnerActor,
		FName LoopKey,
		float PitchMultiplier = 1.0f,
		float VolumeMultiplier = 1.0f,
		float VolumeFadeSeconds = 0.06f);

	/** 动态调节活跃托管循环的低通截止频率（Hz；>=19500 关闭滤波） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback|Loop")
	bool SetManagedLoopLowPassFilter(
		AActor* OwnerActor,
		FName LoopKey,
		float CutoffHz = 20000.0f);

	/** 向活跃托管循环（如 MetaSound MSS_DroneHover）写入连续浮点输入参数 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback|Loop")
	bool SetManagedLoopFloatParameter(
		AActor* OwnerActor,
		FName LoopKey,
		FName ParamName,
		float Value);

	/** 查询指定活跃托管循环底层资产是否为 MetaSoundSource */
	UFUNCTION(BlueprintPure, Category = "GAS Audio|Feedback|Loop")
	bool IsManagedLoopMetaSound(
		AActor* OwnerActor,
		FName LoopKey) const;

private:
	UFUNCTION()
	void HandleLoopOwnerDestroyed(AActor* DestroyedActor);
	UFUNCTION()
	void HandleCombatBarkRequested(AActor* SpeakerActor, EGASFeedbackEvent BarkEvent, float VolumeScale);
	UFUNCTION()
	void HandleBusActorDied(AActor* DeadActor, AActor* KillerActor);
	UFUNCTION()
	void HandleBusCombatHitOccurred(AActor* InstigatorActor, AActor* VictimActor, bool bIsWeakspot, float EffectiveDamage, bool bVictimDiedNow, FVector HitLocation, FVector HitNormal, EPhysicalSurface VictimSurface);
	UFUNCTION()
	void HandleBusGameplaySFXRequested(EGASFeedbackEvent EventType, FVector Location, AActor* ContextActor, float VolumeScale, float PitchScale);
	UFUNCTION()
	void HandleBusSurfaceFeedbackRequested(EGASFeedbackEvent EventType, EPhysicalSurface SurfaceType, FVector Location, FVector Normal, AActor* ContextActor, float VolumeScale, float PitchScale, USceneComponent* AttachedTo);
	UFUNCTION()
	void HandleBusManagedLoopRequested(AActor* OwnerActor, bool bStart, EGASFeedbackEvent EventType, FName LoopKey, bool bAutoDetectSurface, EPhysicalSurface OverrideSurface, float FadeSeconds, float VolumeScale);
	UFUNCTION()
	void HandleBusManagedLoopModulationRequested(AActor* OwnerActor, FName LoopKey, FName FloatParamName, float FloatParamValue, float PitchMultiplier, float VolumeMultiplier, float LowPassCutoffHz);
	UFUNCTION()
	void HandleBusThreatPriorityDuckRequested(float HoldSeconds, float MusicDuckMult, float PlayerSFXScale);
	void DestroyAudioComponentImmediate(UAudioComponent* Comp);
	void HandleThreatDuckRelease();
	bool DetectSurfaceBelowActor(const AActor* Actor, FHitResult& OutHit, EPhysicalSurface& OutSurface) const;
	USoundBase* SelectVariationNonRepeating(EGASFeedbackEvent EventType, EPhysicalSurface SurfaceType, const FGASFeedbackEntry& Entry);
	void LogMissingFeedbackStub(EGASFeedbackEvent EventType, EPhysicalSurface SurfaceType, const FString& PendingHint) const;

	UPROPERTY(Transient)
	TArray<FGASManagedLoopInstance> ActiveManagedLoops;

	mutable TWeakObjectPtr<UGASFeedbackLibraryData> CachedFeedbackLibrary;
	TMap<uint32, int32> LastPlayedVariantMap;
	FTimerHandle ThreatDuckReleaseTimerHandle;
	bool bIsThreatDuckActive = false;
	float ActiveThreatPlayerSFXScale = 1.0f;

	double LastHitFeedbackWorldTime = -1.0;

	uint64 LastFeedbackBudgetFrame = 0;
	int32 ImpactFeedbackCountThisFrame = 0;
};
