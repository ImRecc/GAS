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
class USoundWave;
class USceneComponent;

/**
 * MetaSound 输入参数名称约定常量（需与 MSS_AdaptiveMusic 图表中的 Graph Input 完全一致）
 */
namespace GASAudioParamNames
{
	inline const FName Wave_Bass(TEXT("Wave_Bass"));
	inline const FName Wave_Drums(TEXT("Wave_Drums"));
	inline const FName Wave_Other(TEXT("Wave_Other"));
	inline const FName Wave_Lead(TEXT("Wave_Lead"));

	inline const FName BassGain(TEXT("BassGain"));
	inline const FName DrumsGain(TEXT("DrumsGain"));
	inline const FName OtherGain(TEXT("OtherGain"));
	inline const FName LeadGain(TEXT("LeadGain"));

	inline const FName LowPassCutoffHz(TEXT("LowPassCutoffHz"));
	inline const FName FadeTimeSec(TEXT("FadeTimeSec"));
}

/**
 * 动态配乐战斗状态枚举（垂直分层混音状态机）
 */
UENUM(BlueprintType)
enum class EGASMusicState : uint8
{
	Stopped UMETA(DisplayName = "已停止 (Stopped)"),
	Explore UMETA(DisplayName = "探索 / 战前 (Explore)"),
	Combat  UMETA(DisplayName = "波次激战 (Combat)"),
	Elite   UMETA(DisplayName = "精英 / 高潮 (Elite)"),
	Victory UMETA(DisplayName = "清场收尾 (Victory)")
};

/**
 * 单个配乐状态对应的四轨权重与滤波器配置
 */
USTRUCT(BlueprintType)
struct GAS_API FGASMusicStateMix
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mix", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float BassGain = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mix", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float DrumsGain = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mix", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float OtherGain = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mix", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float LeadGain = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mix", meta = (ClampMin = "100.0", ClampMax = "20000.0"))
	float LowPassCutoffHz = 20000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mix", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float MasterVolume = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mix", meta = (ClampMin = "0.05", ClampMax = "15.0"))
	float TransitionTimeSec = 1.5f;
};

/**
 * 单首曲目条目（支持复用同一 MetaSound 模板传入不同 Stems，或指定独立 SoundBase）
 */
USTRUCT(BlueprintType)
struct GAS_API FGASMusicTrackEntry
{
	GENERATED_BODY()

	/** 曲目逻辑 ID（供 PlayMusicTrackById 调用，如 Track_01 / Track_Boss） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Track")
	FName TrackId = NAME_None;

	/** 可选专用配乐资产（留空则回退使用 UGASAudioSettings::DefaultMusicTemplate） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Track")
	TSoftObjectPtr<USoundBase> MusicSound;

	/** 可选 Bass 分轨（填入后会覆盖 MetaSound 的 Wave_Bass 参数） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stems")
	TSoftObjectPtr<USoundWave> BassWave;

	/** 可选 Drums 分轨（填入后会覆盖 MetaSound 的 Wave_Drums 参数） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stems")
	TSoftObjectPtr<USoundWave> DrumsWave;

	/** 可选 Other 分轨（填入后会覆盖 MetaSound 的 Wave_Other 参数） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stems")
	TSoftObjectPtr<USoundWave> OtherWave;

	/** 可选第 4 轨 Lead / Vocals（仅当 bHasLeadStem 为 true 且填入有效资产时生效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stems")
	TSoftObjectPtr<USoundWave> LeadWave;

	/** 是否启用第 4 轨（纯音乐若删除了 Vocals 轨则保持 false，即使在 Elite 状态也会强制静音 LeadGain） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stems")
	bool bHasLeadStem = false;

	/** 该曲目的基础音量倍率，用于统一不同曲目间的响度平衡 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Track", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float TrackVolumeMultiplier = 1.0f;
};

/**
 * 音频导演编辑器配置面板 (UGASAudioSettings)
 * @Purpose 在 UE 编辑器中通过【Edit -> Project Settings -> Game -> GAS Audio Director】直接配置默认配乐模板、曲库、环境底床与各状态分轨权重
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "GAS Audio Director / 音频与动态配乐配置"))
class GAS_API UGASAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UGASAudioSettings();

	/** 默认自适应配乐模板（通常为 MSS_AdaptiveMusic） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Library")
	TSoftObjectPtr<USoundBase> DefaultMusicTemplate;

	/** 曲目列表（可配置多首歌，每首独立绑定 Bass/Drums/Other/Lead 4 个分轨） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Library")
	TArray<FGASMusicTrackEntry> MusicTracks;

	/** 进入游戏世界 BeginPlay 时是否自动播放默认曲目 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Playback")
	bool bAutoPlayDefaultMusicOnBeginPlay = true;

	/** 自动播放的曲目索引（对应 MusicTracks 下标） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Playback", meta = (ClampMin = "0"))
	int32 DefaultTrackIndex = 0;

	/** 进入游戏时的初始配乐状态 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Playback")
	EGASMusicState InitialMusicState = EGASMusicState::Explore;

	/** 切歌时的默认双轨交叉淡变时长（秒） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Playback", meta = (ClampMin = "0.0", ClampMax = "15.0"))
	float DefaultCrossfadeSeconds = 2.0f;

	/** 暂停/子弹时间 UI 期间是否保持配乐继续播放（对应 UAudioComponent::SetUISound） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Playback")
	bool bMusicPlaysWhenPaused = true;

	/** 默认 2D 环境底床（如赛博雨夜底噪） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Ambience")
	TSoftObjectPtr<USoundBase> DefaultAmbienceBed;

	/** 进入游戏世界 BeginPlay 时是否自动播放 2D 环境底床 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Ambience")
	bool bAutoPlayAmbienceOnBeginPlay = true;

	/** 默认 2D 环境底床音量倍率 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Ambience", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float DefaultAmbienceVolume = 0.45f;

	/** 武器轮盘/低血量压闷模式开启时的强制低通截止频率 (Hz) */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Muffle", meta = (ClampMin = "100.0", ClampMax = "5000.0"))
	float MuffledLowPassCutoffHz = 650.0f;

	/** 压闷状态进出的滤波过渡时长（秒） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Muffle", meta = (ClampMin = "0.02", ClampMax = "5.0"))
	float MuffleTransitionSeconds = 0.2f;

	/** 探索 / 战前状态混音预设 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|State Mixes")
	FGASMusicStateMix ExploreMix;

	/** 普通波次激战状态混音预设 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|State Mixes")
	FGASMusicStateMix CombatMix;

	/** 精英怪登场 / 高潮状态混音预设 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|State Mixes")
	FGASMusicStateMix EliteMix;

	/** 清场收尾状态混音预设 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|State Mixes")
	FGASMusicStateMix VictoryMix;

	/** 遭遇战最终波/高潮波次自动切入的高燃曲目 ID（为空则保持当前曲目并仅切至 Elite 态） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Encounter")
	FName ClimaxTrackId = FName(TEXT("Track_Combat"));

	/** 高潮波次切歌时的双轨交叉淡变时长（秒） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Music|Encounter", meta = (ClampMin = "0.0", ClampMax = "15.0"))
	float ClimaxCrossfadeSeconds = 1.5f;

	/** 全局材质与事件反馈总库 DataAsset（DA_Feedback_Master） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Library")
	TSoftObjectPtr<UGASFeedbackLibraryData> DefaultFeedbackLibrary;

	/** 空反馈槽位是否打印 [FeedbackStub] 日志与屏幕提示（等待后续音频/VFX填充时用于定位触发点） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Debug")
	bool bLogMissingFeedbackStubs = true;

	/** 开火/爆炸触发配乐瞬时回避（Ducking）时的音量倍率 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Ducking", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float MusicDuckVolumeMultiplier = 0.52f;

	/** 单帧允许触发的 Impact/Footstep 反馈最大路数（防霰弹/三连发密集撞墙炸音与粒子尖峰） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Budget", meta = (ClampMin = "1", ClampMax = "32"))
	int32 MaxImpactFeedbackPerFrame = 4;

	/** 配乐回避压低过渡时间（秒） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Ducking", meta = (ClampMin = "0.01", ClampMax = "0.5"))
	float MusicDuckAttackSeconds = 0.04f;

	/** 配乐回避回弹恢复时间（秒） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Feedback|Ducking", meta = (ClampMin = "0.05", ClampMax = "2.0"))
	float MusicDuckReleaseSeconds = 0.25f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnGASMusicStateChanged, EGASMusicState, NewState);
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
 * 全局音频与自适应配乐子系统 (UGASAudioSubsystem)
 * @Purpose 继承 UWorldSubsystem，随游戏关卡生命周期自动创建与清理；提供垂直分层切态、双轨交叉淡变切歌、压闷滤波与 2D 环境底床控制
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

	/** 当配乐状态变化时广播 */
	UPROPERTY(BlueprintAssignable, Category = "GAS Audio|Events")
	FOnGASMusicStateChanged OnMusicStateChanged;

	/** 玩家攻击命中/弱点/击杀反馈多播委托（供 HUD 准星 HitMarker 订阅） */
	UPROPERTY(BlueprintAssignable, Category = "GAS Audio|Events")
	FOnPlayerCombatHitFeedback OnPlayerCombatHitFeedback;

	/** 按 TrackId 播放或交叉淡变切换曲目；CrossfadeSeconds < 0 时使用配置默认值 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Music")
	bool PlayMusicTrackById(FName TrackId, EGASMusicState InitialState = EGASMusicState::Explore, float CrossfadeSeconds = -1.0f);

	/** 按配置数组索引播放或交叉淡变切换曲目；CrossfadeSeconds < 0 时使用配置默认值 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Music")
	bool PlayMusicTrackByIndex(int32 TrackIndex, EGASMusicState InitialState = EGASMusicState::Explore, float CrossfadeSeconds = -1.0f);

	/** 直接使用指定的 SoundBase 资产播放自定义配乐 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Music")
	bool PlayCustomMusicSound(USoundBase* MusicSound, EGASMusicState InitialState = EGASMusicState::Explore, float CrossfadeSeconds = -1.0f, float VolumeMultiplier = 1.0f, bool bTrackHasLeadStem = false);

	/** 切换当前配乐状态（Explore / Combat / Elite / Victory / Stopped）；OverrideTransitionSeconds < 0 时使用该状态默认过渡时间 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Music")
	void SetMusicState(EGASMusicState NewState, float OverrideTransitionSeconds = -1.0f);

	/** 淡出并停止当前配乐 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Music")
	void StopMusic(float FadeOutSeconds = 1.5f);

	/** 按来源 Reason 开关压闷低通效果（如 WeaponWheel / LowHealth），多来源并存时仅当全部关闭才恢复通透 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Music")
	void SetMusicMuffled(bool bMuffled, FName Reason = FName(TEXT("Default")));

	/** 强制清除所有压闷来源并恢复当前状态的正常滤波频率 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Music")
	void ClearAllMusicMuffles();

	/** 查询当前是否处于任意压闷状态 */
	UFUNCTION(BlueprintPure, Category = "GAS Audio|Music")
	bool IsMusicMuffled() const { return ActiveMuffleReasons.Num() > 0; }

	/** 播放或平滑切换全局 2D 环境底床（VolumeMultiplier < 0 时使用配置默认值） */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Ambience")
	bool PlayAmbienceBed(USoundBase* AmbienceSound, float FadeInSeconds = 2.0f, float VolumeMultiplier = -1.0f);

	/** 淡出并停止全局 2D 环境底床 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Ambience")
	void StopAmbienceBed(float FadeOutSeconds = 2.0f);

	/** 单节点接入遭遇战波次开始：普通波次切 Combat（推入鼓组），最终波自动交叉淡变切入 ClimaxTrackId + Elite 态 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Encounter")
	void NotifyEncounterWaveStarted(int32 WaveIndex, int32 TotalWaves);

	/** 单节点接入遭遇战清场胜利：平滑切回 Victory 状态 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Encounter")
	void NotifyEncounterCleared();

	/** 获取当前配乐状态 */
	UFUNCTION(BlueprintPure, Category = "GAS Audio|Music")
	EGASMusicState GetCurrentMusicState() const { return CurrentMusicState; }

	/** 获取当前曲目 ID */
	UFUNCTION(BlueprintPure, Category = "GAS Audio|Music")
	FName GetCurrentTrackId() const { return CurrentTrackId; }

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

	/** 开火/爆炸瞬时回避配乐音量，随后自动平滑回弹 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback")
	void TriggerMusicDuck(float HoldSeconds = 0.18f, float DuckMultiplier = -1.0f);

	/** 高危预警（狙击大灯泡 / 自爆无人机逼近）临时压低配乐及非威胁玩家枪声/脚步，确保警告穿透混音 */
	UFUNCTION(BlueprintCallable, Category = "GAS Audio|Feedback")
	void TriggerThreatPriorityDuck(float HoldSeconds = 0.85f, float MusicDuckMult = 0.35f, float PlayerSFXVolumeScale = 0.55f);

	/** 立即清除威胁优先级压低与音乐闪避状态（供软重生/关卡重启调用） */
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
	void HandleBusPlayerLowHealthChanged(bool bIsLowHealth);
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
	bool StartTrackInternal(const FGASMusicTrackEntry& Entry, EGASMusicState InitialState, float CrossfadeSeconds);
	void ApplyMixToComponent(UAudioComponent* TargetComp, const FGASMusicStateMix& Mix, float TransitionSeconds, bool bApplyVolumeViaAdjust) const;
	void ApplyCurrentMixToActiveMusic(float OverrideTransitionSeconds);
	FGASMusicStateMix GetMixForState(EGASMusicState State) const;
	void FadeOutAndRetireMusicComp(UAudioComponent* Comp, float FadeOutSeconds);
	void DestroyAudioComponentImmediate(UAudioComponent* Comp);
	void HandleMusicDuckRelease();
	void HandleThreatDuckRelease();
	bool DetectSurfaceBelowActor(const AActor* Actor, FHitResult& OutHit, EPhysicalSurface& OutSurface) const;
	USoundBase* SelectVariationNonRepeating(EGASFeedbackEvent EventType, EPhysicalSurface SurfaceType, const FGASFeedbackEntry& Entry);
	void LogMissingFeedbackStub(EGASFeedbackEvent EventType, EPhysicalSurface SurfaceType, const FString& PendingHint) const;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> ActiveMusicComp = nullptr;

	TWeakObjectPtr<UAudioComponent> FadingOutMusicComp;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AmbienceComp = nullptr;

	UPROPERTY(Transient)
	TArray<FGASManagedLoopInstance> ActiveManagedLoops;

	mutable TWeakObjectPtr<UGASFeedbackLibraryData> CachedFeedbackLibrary;
	TMap<uint32, int32> LastPlayedVariantMap;
	FTimerHandle MusicDuckReleaseTimerHandle;
	FTimerHandle ThreatDuckReleaseTimerHandle;
	bool bIsMusicDucked = false;
	float CurrentDuckMultiplier = 1.0f;
	bool bIsThreatDuckActive = false;
	float ActiveThreatPlayerSFXScale = 1.0f;

	EGASMusicState CurrentMusicState = EGASMusicState::Stopped;
	FName CurrentTrackId = NAME_None;
	float CurrentTrackVolumeMultiplier = 1.0f;
	bool bCurrentTrackHasLeadStem = false;
	TSet<FName> ActiveMuffleReasons;
	double LastHitFeedbackWorldTime = -1.0;

	uint64 LastFeedbackBudgetFrame = 0;
	int32 ImpactFeedbackCountThisFrame = 0;
};
