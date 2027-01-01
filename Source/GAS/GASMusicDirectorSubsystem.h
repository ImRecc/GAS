// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Chaos/ChaosEngineInterface.h"
#include "Engine/StreamableManager.h"
#include "GASMusicThemeData.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "GASMusicDirectorSubsystem.generated.h"

class AActor;
class UAudioComponent;
class USoundBase;

UENUM(BlueprintType)
enum class EGASMusicMood : uint8
{
	Stopped         UMETA(DisplayName = "已停止"),
	Explore         UMETA(DisplayName = "探索"),
	Combat          UMETA(DisplayName = "交火"),
	Climax          UMETA(DisplayName = "高潮"),
	PostCombatQuiet UMETA(DisplayName = "战后留白")
};

USTRUCT()
struct FGASMusicStackEntry
{
	GENERATED_BODY()

	TWeakObjectPtr<UObject> Source;

	UPROPERTY(Transient)
	TObjectPtr<UDA_MusicTheme> Theme = nullptr;

	int32 Priority = 100;
	uint64 PushOrder = 0;
};

USTRUCT()
struct FGASPreloadedThemeSounds
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> Sounds;
};

USTRUCT()
struct FGASMusicDeckState
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AudioComp = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> CurrentSound = nullptr;

	TWeakObjectPtr<UDA_MusicTheme> SourceTheme;
	EGASMusicMood SourcePoolMood = EGASMusicMood::Stopped;
	int32 TrackPoolIndex = INDEX_NONE;

	float TrackVolumeMultiplier = 1.0f;
	float RawDurationSec = 0.0f;
	float TrimEndSec = 0.0f;
	float PlaybackPosSec = 0.0f;
	float FadeAlpha = 0.0f;
	float FadeSpeed = 0.0f;
	bool bIsFadingOut = false;
	bool bIsPlayingTrack = false;
};

USTRUCT()
struct FGASAmbienceDeckState
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AudioComp = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> CurrentSound = nullptr;

	TWeakObjectPtr<UDA_MusicTheme> SourceTheme;

	float CurrentBaseVolume = 1.0f;
	float TargetBaseVolume = 1.0f;
	float BaseVolumeInterpSpeed = 1.0f;
	float RawDurationSec = 0.0f;
	float PlaybackPosSec = 0.0f;
	float FadeAlpha = 0.0f;
	float FadeSpeed = 0.0f;
	bool bIsFadingOut = false;
	bool bIsPlaying = false;
};

/**
 * 职责：独立管理关卡背景音乐与常驻 2D 环境底噪的主题优先级栈（Boss/事件 300 > 区域盒 200 > 关卡默认 100）、战况情绪切歌、A/B 双碟无缝淡变与压闷/闪避压制，与 GASAudioSubsystem 零耦合。
 * 生命周期：仅在 GameWorld 创建，切关或退出 PIE 时在 Deinitialize 强制停毁音乐与环境双碟并清零状态；外部资产入口为 UDA_MusicTheme 与 AMusicZoneVolume。
 * 情绪触发速查：Explore(首推主题且无遭遇战 / 脱战或清场经 PostCombatQuiet 回落) | Combat(玩家有效命中敌怪或受伤 / BP_EncounterManager 刷波锁定) | Climax(BP_EncounterManager 多波次末波锁定) | Stopped(初始态 / Deinitialize / 控制台强停，仅停音乐不断环境音)。
 * 验收命令：PIE 控制台运行 gas.music.stack、gas.music.state <explore|combat|climax|stop>、gas.music.next、gas.music.testpress <muffle|duck|clear>、gas.ambience <0|scale>。
 */
UCLASS()
class GAS_API UGASMusicDirectorSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override;

	/** 将音乐主题按来源 Source 与优先级压入主题栈（Boss/事件建议 300，区域盒 200，关卡兜底 100）；同一 Source 重复压栈会原地覆盖。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Music")
	void PushMusicTheme(UObject* Source, UDA_MusicTheme* Theme, int32 Priority = 200);

	/** 按来源 Source 弹出对应音乐主题（Actor 死亡时也会通过 OnActorDied 自动弹出），并平滑交叉淡回次高优先级主题。 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Music")
	void PopMusicTheme(UObject* Source);

	/** 返回单行完整运行实况（主题栈、战况与遭遇战锁、A/B 碟曲名与秒数、Muffle/Duck 与环境音状态），供 gas.music.stack 输出。 */
	UFUNCTION(BlueprintPure, Category = "GAS|Music")
	FString GetMusicDebugSummary() const;

	void DebugSetMusicMood(EGASMusicMood NewMood);
	void DebugSkipToNextTrack();
	void DebugApplySuppressionTest(const FString& Mode);
	void DebugSetAmbienceScale(float VolumeScale);
	float GetAmbienceDebugScale() const { return AmbienceDebugVolumeScale; }

private:
	UFUNCTION()
	void HandleBusEncounterMusicStateChanged(bool bActive, bool bIsClimax);
	UFUNCTION()
	void HandleBusMusicDuckRequested(float HoldSeconds, float DuckMultiplier);
	UFUNCTION()
	void HandleBusMusicMuffleChanged(FName Reason, bool bEnable);
	UFUNCTION()
	void HandleBusMusicSuppressionClearRequested();
	UFUNCTION()
	void HandleBusCombatHitOccurred(
		AActor* InstigatorActor,
		AActor* VictimActor,
		bool bIsWeakspot,
		float EffectiveDamage,
		bool bVictimDiedNow,
		FVector HitLocation,
		FVector HitNormal,
		EPhysicalSurface VictimSurface);
	UFUNCTION()
	void HandleBusActorDied(AActor* DeadActor, AActor* KillerActor);
	UFUNCTION()
	void HandleBusPlayerLowHealthChanged(bool bIsLowHealth);
	UFUNCTION()
	void HandleBusThreatPriorityDuckRequested(float HoldSeconds, float MusicDuckMult, float PlayerSFXScale);

	// [机理] 基于真实壁钟时间驱动 A/B 双碟等功率交叉淡变、低通压闷对数频移与快压慢抬闪避包络，到位即停算并杜绝慢动作变调。
	void TickAudioDecks(float RealDeltaTime);

	// [机理] 基于真实壁钟时间驱动常驻环境音 A/B 双碟等功率淡变、进战温和压低与非循环素材曲尾接力，完全免疫配乐压闷与闪避。
	void TickAmbienceDecks(float RealDeltaTime);

	// [机理] 依据有效曲尾(Duration-TrimEndSec)剩余淡变窗口触发 A/B 碟接力，多曲走不重复洗牌防 bLooping 锁死，单曲无缝续播并结合起播点与 Stinger 抗单调。
	void AdvanceOrSwitchTrack(bool bAllowStartOffset, bool bPlayCombatStinger);

	void RequestAsyncPreloadForTheme(UDA_MusicTheme* Theme);
	void PruneInvalidStackAndCache();
	UDA_MusicTheme* ResolveTopTheme() const;
	void RefreshActiveThemeIfChanged();
	void RefreshAmbienceForActiveTheme(UDA_MusicTheme* PreviousTheme = nullptr, float OverrideFadeSec = -1.0f);
	void StartAmbienceOnDeck(int32 DeckIdx, UDA_MusicTheme* Theme, USoundBase* LoadedSound, float CrossfadeSec);
	void FadeOutAllAmbienceDecks(float FadeSec);
	void DestroyAmbienceDeckImmediate(FGASAmbienceDeckState& Deck);
	float GetCurrentAmbienceCrossfadeSec(const UDA_MusicTheme* FallbackTheme = nullptr) const;
	float GetTargetAmbienceCombatScale() const;
	void TransitionToMood(EGASMusicMood NewMood, bool bPlayStingerOnCombatEnter);
	const TArray<FGASMusicTrackItem>* ResolveTrackPool(const UDA_MusicTheme* Theme, EGASMusicMood Mood, EGASMusicMood& OutEffectivePoolMood) const;
	int32 PickNextTrackIndex(const UDA_MusicTheme* Theme, EGASMusicMood PoolMood, int32 TrackCount);
	float ComputeEntryOffsetSec(const FGASMusicTrackItem& Item, float RawDurationSec, float CrossfadeSec, bool bAllowStartOffset) const;
	void StartTrackOnDeck(int32 DeckIdx, UDA_MusicTheme* Theme, EGASMusicMood PoolMood, int32 PoolIndex, const FGASMusicTrackItem& Item, USoundBase* LoadedSound, float CrossfadeSec, float StartOffsetSec);
	void FadeOutAllDecks(float FadeSec);
	void PlayCombatEnterStinger(const UDA_MusicTheme* Theme);
	void SetMusicMuffledInternal(FName Reason, bool bEnable);
	void RequestMusicDuckInternal(float HoldSeconds, float DuckMultiplier);
	void ClearAllMusicSuppressions();
	void ApplyLowPassToDeck(FGASMusicDeckState& Deck) const;
	void DestroyDeckImmediate(FGASMusicDeckState& Deck);
	float GetCurrentCrossfadeSec() const;
	float GetTargetMoodVolumeBoost() const;

	UPROPERTY(Transient)
	TArray<FGASMusicStackEntry> ThemeStack;

	UPROPERTY(Transient)
	TObjectPtr<UDA_MusicTheme> ActiveTheme = nullptr;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UDA_MusicTheme>, FGASPreloadedThemeSounds> PreloadedThemeSounds;

	UPROPERTY(Transient)
	FGASMusicDeckState Decks[2];

	UPROPERTY(Transient)
	FGASAmbienceDeckState AmbienceDecks[2];

	TArray<TWeakObjectPtr<UAudioComponent>> ActiveStingerComps;
	TMap<TObjectKey<UDA_MusicTheme>, TSharedPtr<FStreamableHandle>> ActiveLoadHandles;
	FStreamableManager StreamableManager;

	struct FShuffleDeckState
	{
		TArray<int32> RemainingIndices;
		int32 LastPlayedIndex = INDEX_NONE;
	};
	TMap<uint32, FShuffleDeckState> TrackShuffleMap;

	int32 ActiveDeckIndex = 0;
	int32 ActiveAmbienceDeckIndex = 0;
	uint64 NextPushOrder = 1;
	double LastTickRealTime = -1.0;

	EGASMusicMood CurrentMood = EGASMusicMood::Stopped;
	bool bEncounterLocked = false;
	bool bEncounterIsClimax = false;
	bool bPendingStartAfterPreload = false;
	bool bPendingStingerAfterPreload = false;
	bool bPendingAmbienceAfterPreload = false;

	float CombatDecayRemainingSec = 0.0f;
	float PostCombatQuietRemainingSec = 0.0f;
	float CurrentMoodVolumeBoost = 1.0f;
	float CurrentAmbienceCombatScale = 1.0f;
	float AmbienceDebugVolumeScale = 1.0f;
	float CurrentAmbienceDebugScale = 1.0f;

	TSet<FName> ActiveMuffleReasons;
	float CurrentMuffleCutoffHz = 20000.0f;
	bool bMuffleSettled = true;

	float DuckTargetMultiplier = 1.0f;
	float DuckHoldRemainingSec = 0.0f;
	float CurrentDuckMultiplier = 1.0f;
};
